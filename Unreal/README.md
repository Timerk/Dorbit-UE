# Dorbit · Five-sector flight trial

See [Xbox-style controls](CONTROLLER.md) for flight, menus, rebinding and
controller testing limits. The [acceptance record](ACCEPTANCE.md) tracks
what still needs verification in the migration.

Fly the Waymark or one of eleven other hulls through M1 / Outpost 01 in Unreal Engine 5.9. This local Windows prototype uses the starting state of the sector. The launch pad, Twin Tidal Docks, hunting lane, Outer Patrol gate, survey sites and Aegis Array share the Godot map's coordinates. This port starts from [the standalone flight prototype](https://github.com/Timerk/Dorbit/tree/63c4bf1a23cbf1573df11f3d0f3beb84cd9bbbc6/Unreal).

The [migration plan](MIGRATION.md) tracks the full port. The Windows build
can fly solo or join a dedicated Linux flight server. Both modes support
[five connected sectors](#travel-between-sectors) with five patrols and up to two story contacts each,
shared cargo drops, a [twelve-hull shipyard](#shipyard), [equipment engineering](#engineering)
and the [defense of Outpost 01](#defend-outpost-01).

## Main menu

The Windows game and `trial.py play` open the main menu. Use the mouse or
Up, Down and Enter. **Fly offline** opens the guest on this device. Press
**F7** in flight to pause the guest or view a private session. **F6**
opens settings and controls, where you can also click **Main menu**.
Choose **Quit to desktop** and confirm to exit.
Editor PIE, pairs, tours and scripted flights keep their direct startup.
A direct `-FlightServer` launch skips the main menu. An interactive
pilot who connects docked starts at Preflight and must choose Launch.

Issued pilots on **--pilots** arrive docked at Outpost 01. Other pilots
see your ship only after launch. A guest requests a berth on first entry.
**Preflight** shows your active hull, supplies and current mission.
Use the mouse or arrows and Enter. **B** opens station services, **7** the
shipyard and **L** the journal. **Esc** returns from those panels.
**Backspace** toggles the offline wingman. Press **Enter** on Launch to fly.
If docking is unavailable, choose **Continue flight**. Returning from **F7**
resumes the same flight without docking again.

To end a sortie anywhere, open **F6** or **Start**, choose **Return to station**
and confirm within five seconds. This keeps your pilot connected and brings
you to Outpost 01. Damage, cargo, ammunition and cooldowns carry over. A
mid-wave retreat costs one gate life. During rescue, wait for the remaining
timer before launching. Use ordinary **Enter** docking for local service.

In flight, short control prompts highlight the actions you have tried. The
first survey adds the control strip, First Contact adds the target readout
(an earlier lock also shows it), and Beacon Parts adds station shortcuts.
You can still use the controls before the prompts appear.

For **Private multiplayer**, set [DORBIT_PILOT_FILE](#operator-issued-pilots)
before launching. Use a matching Linux server on a trusted LAN or VPN.
Choose IPv4 or TCP port and type to replace, Backspace to edit or Delete
to clear. Select **Connect**. Esc cancels an attempt. The game remembers
only the address and port of the last successful login in `DorbitUE/Server.txt`.
It waits for you to connect on the next launch.

Select **Enter flight** after login, then **Launch** in Preflight. Once
launched, online flight continues while the menu is open. F7 and **Disconnect** return to the connection form.
After a lost connection, retry with Enter or go back to fly offline.
The guest stays paused in memory during multiplayer. Choose **Resume
guest flight** to return to the same ship. Closing the game ends the
flight and retains saved progression.

Run `py -3.12 Unreal/trial.py check --menu` to exercise the main menu,
invalid port correction, guest launch, F7, settings and resume on a private
desktop with a disposable guest. Inspect `MainMenu.png`, `Connection.png`,
`Preflight.png`, `FirstFlight.png`, `Cockpit.png`, `Quickslots.png`, `SectorChart.png`,
`NetworkChart.png` and `Radar.png` under `Unreal/Saved/`. The probe starts
with the radar hidden and enables it for the radar shot. The check also
changes and resets a quickslot and closes both charts. It uses no network,
issued credential or personal settings.
For a real login, rejection or server loss, run the
[menu session checks](#check-menu-sessions) against a disposable authority.

### Local session reports

The interactive packaged Windows client records a session when the flight
pilot starts. If the previous session had no normal exit, the main menu
shows a notice. A forced stop or power loss can also leave a marker.
Use **D**, controller **X**, or click the notice to dismiss it. You can
keep using the menu without dismissing it.

The latest report in %LOCALAPPDATA%\\DorbitUE\\Reports\\LastSession.txt
contains a fixed explanation and UTC start and detection times. It stays
local. This feature never copies logs, dumps, credentials or save data.
It tracks only the first concurrent client. Editor runs, unattended
checks, headless clients and custom user directories skip reporting.
An empty `Session.active` marker after a clean exit is normal.

To run the Windows fixture from a Visual Studio developer prompt, use
`py -3.12 -m unittest discover -s tests -p test_session_reports.py`.
It simulates crashes with temporary files and never launches Unreal.

## Standalone Windows build

For a static review of the fleet and environments, run
`py -3.12 Unreal/trial.py check --catalog` on Windows. The editor uses a
private desktop and the unsaved gallery. Allow about 1 GB per run. In
`Unreal/Saved/Catalog-<run number>/` the first 175 Full HD images show
the 12 player hulls and 23 contact roles in catalog order. Each set begins
with a stationary chase view using the regular flight HUD. The enemy is
about 156 m from the pilot. Bow, beam, stern and underside views use a
separate 60-degree horizontal camera fitted to the mesh and hide the HUD.
The Harbinger and Shield Drone use their runtime assault paint on the
Overlord and Skirmisher meshes. These are isolated hulls without combat
effects, wave formations or the barrier. The last 16 views show opposite
approaches to the five sector hubs and three arena exits in the chase camera.

Each run checks the shot sequence, mesh, map, role paint, HUD state,
diagnostic framing and fresh, distinct 1920 × 1080 captures. The Catalog
log records camera poses and lens angles. These staged stills support
visual review. Gameplay reachability, material fidelity, real-time motion
and approval need separate evidence.

For a motion review, run `py -3.12 Unreal/trial.py check --motion`.
The private editor flight writes 300 numbered Full HD PNG frames under
`Unreal/Saved/Motion-*/`. Allow about 1 GB per run. View the sequence
at 30 FPS to inspect the lock, impacts, debris and boost with the HUD
visible. Use the separate pair check for frame pacing because capturing
an image every other tick stalls the renderer.

Run `py -3.12 Unreal/trial.py check --salvo-motion` for a four-second
gallery pass with overlapping Kite I and Rook S launches against two Scouts.
The private desktop writes 120 Full HD frames to `Unreal/Saved/Salvo-*/`.
Play them at 30 FPS to check launch separation, convergence and wake decay.
The check also verifies ammunition, four outcomes and smoke expiry.
Repeat with `check --salvo-side` to look down on the same Scouts from
above the patrol. Each run creates a separate capture directory.

Run `py -3.12 Unreal/trial.py check --fleet-motion` to compare all twelve
player hulls on the same departure. The private editor flight uses the
in-memory gallery, with the normal chase camera and HUD. It checks each
hull, bank, boost and exhaust layout and saves 30 Full HD frames per ship
under `Unreal/Saved/Fleet-*/`. Play the 360 PNGs in filename order at 30 FPS
to compare the engine trails and camera framing. Allow about 1.2 GB per run.
The same run saves five Full HD stills in `Unreal/Saved/RollCall-*/`.
They show the M1 ferry transponder and lifeboat, the first M2 sling ring,
and an M3 bell tower before the memorial lights connect all three towers.
The gallery places the Waymark near each site with the flight HUD visible
and leaves your guest profile and cockpit settings untouched.

Run `py -3.12 Unreal/trial.py check --route-motion` for the guest upgrade,
restart and seven jumps with five extra one-second clips. In the new
`Unreal/Saved/Route-*/` directory, play frames 000–029 for Outer Patrol,
030–059 for Debris Fields, 060–089 for Frontier, 090–119 for Last Light
and 120–149 for the first Vashar wave. Each sequence uses 30 FPS with
the cockpit visible. The normal journey check skips these readbacks.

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
both gallery encounters, the flight tour and 19 fresh Full HD captures.
It also checks an upgrade, a ship change, a restart, seven sector jumps
and entry into the Vashar Rift. Two campaign launches verify crew and
intercepts. Two fresh pilots exercise the main menu, cockpit, both maps,
engineering and the assault on Outpost 01. Run the separate
[issued pilot check](#check-issued-access-in-the-windows-package) to
verify login, reconnect and sound in this build.

After the copied-package check, you can repeat all seven launches against
a trusted, already deployed release. Supply the absolute directory that
contains the top-level `Dorbit.exe`.

```powershell
py -3.12 Unreal/trial.py check-package --installed "D:\Games\Dorbit\Windows"
```

Keep the matching `build/ue59/standalone/Windows` on the test PC. The
launcher accepts that directory itself or a byte-identical copy, ignoring
`Saved` folders and `.pdb` files. It runs the bootstrap in place on a private
desktop with one temporary `-UserDir` for both guest restarts. Logs and
verified captures stay in `Unreal/Saved/Installed-<run number>/`. The test
leaves the installation and player saves alone. Keep running plain
`check-package` to verify the game works outside the checkout.

For a quicker check before cooking, run
`py -3.12 Unreal/trial.py check --journey`. This opens two unattended
editor game sessions on a private desktop. They share a fresh profile in
`Unreal/Saved/DorbitUE/Automation/<run number>/` and use the same receipt,
route and screenshot checks as the packaged journey. Run the normal
`check` for editor automation and the flight tour, and `check-package` to
verify that the standalone build works outside the checkout.

The packaged check also runs a second guest through Comms Check, the
journal and Roll Call with an escort. For this part alone in the editor,
run `py -3.12 Unreal/trial.py check --crew`. The guest docks, accepts
three hunts and launches. It flies to the first mission on autopilot,
tracks a job, jumps from the M2 gate and restarts. Both launches check
the three hunt targets, earned credits, mission, tracked job and revision.
Inspect `HuntBoard.png`, `HuntsDocked.png` and `HuntsFlight.png` for the
contracts. The remaining captures are `Journal.png`, `RollCall.png`, `CrewJump.png` and
`CrewReturn.png` in `Unreal/Saved/`. After that restart check, the test
places the ship near a lost memory, verifies the 2,000 CR and two research
points, then stages the First Light encounter. Inspect `LostMemory.png`
and `FirstLight.png` for the signal and the extra contact. In `DefenseScan.png`,
verify the Far dish scan meter and AIM marker remain visible alongside
the M1 defense warning after the pilot stops tracking Roll Call. The test guest
and wingman setting are isolated from your game.

Run `py -3.12 Unreal/trial.py check --outpost` for one unattended editor
flight on a private desktop. It reserves a fresh guest under
`Unreal/Saved/DorbitUE/Automation/Crew/<run number>/` and supplies credits
and Foundry materials. Simulated keys upgrade the Waymark's first Tern I
to Hunter +1, then buy, fit and enable Quartermaster. After launch the
check unlocks defense, skips the quiet countdown and warning, and places
the ship beside the first wave. It checks the debits, controller state
and sight lines to the attacked emitter and a live Scout. Inspect the fresh
1920 × 1080 captures `Engineering.png` and `Utilities.png` under `Unreal/Saved/`.
In `Assault.png` the selected emitter must differ from the attacked lane.
P flies from the broadside to Alpha during the Charlie attack. Alt+N
selects Bravo. D interrupts the second approach, a right-button drag
steers manually, then P resumes. No ship placement occurs between
the broadside and the second stop. Compare `DefenseArrival.png` and
`BravoArrival.png` with `AlphaSide.png` and `BravoSide.png`. The latter
pair uses a diagnostic camera. Look for two `DORBIT_STOP` lines and
`DORBIT_APPROACH_OK`. Each gap is a lower bound in metres from the
rendered hull's bounding sphere to the closest of the three 24 m emitter
envelopes during that leg. Both stops must report `allLanes=1`.

Run `py -3.12 Unreal/trial.py check-package --departure-motion` to record
the packaged guest's first launch through the first kill. Check the
`DORBIT_HUNT_OK` receipt and the 30 fps sequence in
`Unreal/Saved/Hunt-<run>/`. The test uses a scripted guest introduction
and equipment purchase, then flies and fires with simulated keys. The
4.25 s bay view hides the HUD and cuts to an exterior camera at 2.1 s.
It moves the displayed hull only. Reduced motion skips the shot. Flight
input can interrupt it. Check the return to the chase camera, engine
alignment, reticle, target and incoming fire with the HUD restored.

On an ordinary gate crossing the destination and threat appear for up
to 3.5 s. Navigation panels, combat and rescue take priority. A local
warp, fresh spawn or forced return should not show a new-sector title.

Run `py -3.12 Unreal/trial.py check-package --boss-motion` to record
eight seconds of the Harbinger fight on a disposable packaged guest.
Find 240 full-HD frames at 30 fps and the log in `Unreal/Saved/Boss-<run>`.
The outpost check stages the account, skips quiet periods and clears
the earlier waves and final Sentinel with accelerated fire. It positions
the ship about 196 m from the Harbinger before recording. During the take
the pilot tracks the boss and locks each target automatically. Eight
scripted laser volleys use boosted test damage and normal cooldowns.
The simulation runs at 60 Hz with no cuts, enemy edits or clock skips.

Inspect the HUD, beams and impacts around frames 30 (shield hit), 52
(barrier and three drones), 74 (blocked hit), 99 and 121 (drone kills),
143 (last drone and exposed hull), 168 (hull hit) and 196 (destruction).
The check verifies the ordered states, projected contacts, impact effects,
saved victory rewards and frame set. Review the images for readability.

Run `py -3.12 Unreal/trial.py check-package --approach-motion` to capture
both legs at 30 frames per simulated second. The frame sequence under
`Unreal/Saved/Approach-<run number>/` includes the diagnostic camera cuts.
The test uses simulated Unreal input events on a private desktop.
Watch the result at 1× with the HUD visible. Measure performance separately.

The same test then follows the defense through all four waves and a
second attack through defeat. The isolated pilot gets stronger shots
and the test advances idle time in batches. The simulation still decides
whether hits land, how the barrier and drones respond, who earns rewards
and when the relay jams. `DORBIT_DEFENSE_OK` requires all four wave credits,
victory rewards, a later defeat and a 600-second jam. Review
`AssaultWave2.png`, `AssaultWave3.png`, `Harbinger.png`,
`HarbingerBarrier.png`, `HarbingerExposed.png`, `OutpostVictory.png`
and `OutpostDefeat.png`. Both package checks require these images too.

### Check saved flight preferences

Run `py -3.12 Unreal/trial.py check-package --preferences` on a current
Development package. Two bounded launches on a private desktop share one
disposable guest and temporary `-UserDir`. Simulated keys change the F6
mixer and vision palette, swap W and H in F5 and set
Low quality, a 117 FPS cap and 130% HUD size. The second launch checks
the restored values, hides and reveals the HUD with W and flies with H.
Display settings stay unapplied during unattended runs. Audio is off.

Look for one `DORBIT_PREFERENCES_OK` per log in
`Unreal/Saved/Preferences-<run>/`. Review Mixer, Vision, Bindings and
Graphics there. Compare `HUD115.png` with `HUD130.png` after restart.
Check for overlap around the radio, Sentinel hunt, target and radar.
The four Survey captures then freeze the pawn and stage the second
mission's hints with ten quickslots and 160% captions. Compare Keys and
Pad at each size. The strip should sit below the slots, between the
speed dial and target readout. These views exercise the hint labels
without requiring a physical controller or advancing the saved story.

### Check station pointer controls

Run `py -3.12 Unreal/trial.py check-package --services` against a current
Development package. Two bounded private desktop launches use independent
temporary guest directories at 1920 × 1080 and 1280 × 720. Each profile is
staged with 3,100,000 credits and five Emberglass to cover a two-copy
purchase and two controllers. This checks input and persistence. It does
not measure the time needed to earn those resources.

The probe clicks through the main menu, berth, Tern II quote, drag fitting,
hunt board, utilities and laser boost, then returns to the berth. After
launch it uses F5 to open and close the editor, drags both controllers
onto the bar and clicks them in flight. It opens the live picker, assigns
and clears slot ten, then selects an unassigned Pulse tier. It reveals,
resizes and moves the radar before checking the eleven committed orders
on disk. Review thirteen PNGs per size under `Saved/Services-<run>`
for clipping, readability and hover placement. The unattended settings
path is empty, so assignments stay in memory during the probe.

### Check both campaign endings

Run `py -3.12 Unreal/trial.py check-package --campaign`. The two private
desktop launches use separate temporary profiles for each channel. The
first completes missions 1–46 on each profile. The second reopens them
at Night Shift and completes 47–64, then verifies each saved choice and
its final radio text. Look for ordered `DORBIT_MISSION` lines and
`DORBIT_STORY_OK` for Public and Private in both logs under
`Unreal/Saved/Campaign-<run number>/`.

The script sends ordinary flight and station commands to the packaged
offline authority at fixed simulation steps. It starts with the normal
guest balance, uses seed 701, earns purchases from hunts and flies the
routes with the wingman. It neither places the ship at objectives nor
grants mission progress. This checks simulation, save files and story
text. It bypasses player controls and rendering for the campaign steps.
Use the menu, guest, crew and outpost flights to test the interface.

### Review both campaigns in the cockpit

Run `py -3.12 Unreal/trial.py check-package --campaign-cockpit` with a
fresh Development package. Each route uses one disposable offline pilot
and three private desktop launches. The pilot earns missions 1–46, reopens
at Night Shift to finish 47–64, then reopens the completed log. Look under
`Unreal/Saved/CampaignCockpit-<run>/<route>/<part>/` for the logs and
75 full HD screenshots per route. Check the journal pages, prior entries,
the signal at Nineteen, the final channel meter and both ending screens.

The script boots directly into flight. It batches normal authority commands
at seed 701, verifies the save after each reward and pauses the simulation
for the gameplay HUD. Simulated L, Home, Up and End input opens the journal,
requests each radio briefing and checks earlier entries on return. The HUD
must draw the expected objective, log entry and final choice. The test checks
the current caption, clearing prior speech between missions. An intercept
can take priority on screen. The muted check leaves audio playback, text
legibility, normal pacing and manual piloting for separate review.

### Rehearse a release and rollback

Use the [isolated release rehearsal](RELEASE_REHEARSAL.md) for executable
replacement, saved progress, synthetic imports and rollback verification.

Use disposable pilots and a private network. Keep the previous client,
matching server binary, collider file and release identifier together.
Record the wire and profile versions for both releases. A staged update
needs compatible versions or a separately tested conversion. The
[Godot import rehearsal](SAVE_REHEARSAL.md) writes anonymous v22 test
profiles with per-copy upgrades and per-hull utilities. Keep these
separate from issued pilots.

1. Copy the full Windows directory to an empty staging directory. Keep
   the installed version intact. Run `check-package` on the build host
   to verify startup outside the checkout and guest persistence. Repeat
   on a clean Windows x64 host with the required runtime before release.
   Use an isolated Windows test account for manual checks. Packaged
   players keep the offline guest under the user's settings directory
   in `DorbitUE/Offline/guest.profile`. Preserve the whole `DorbitUE`
   directory and any separately issued pilot file privately.
2. Drain the test authority, stop it cleanly and copy the **whole**
   pilot directory, including the registry, issued marker, profiles
   and trade state. Preserve owner and modes. Retain the checkpoint
   untouched. If a transaction was interrupted, first recover a working
   copy with the matching previous build and verify both participants.
   Stop on a recovery error. Never remove a pending journal.
3. Start the candidate on a separate writable copy. Check new and
   returning pilots, balances and ship loadouts. Trade an engineered
   spare and verify its path and level on the receiving pilot after
   restart. Check that the sender no longer owns that copy. Run the two- and ten-pilot
   `check-pair` trials against a separate disposable test authority.
   Those trials use development profiles. They do not test issued logins.
4. Stop the candidate and keep its changed store separate. Restore
   the previous binaries **and** fresh copies of the original server
   and client checkpoints. Check both returning balances and confirm
   that the candidate-only transaction is absent. A rollback discards
   later progress. Keep real players off these test stores.

On Linux, this loopback rehearsal issues two temporary pilots, copies a
stopped store, updates and restarts the candidate, then checks the
restored balances and unchanged checkpoint. It uses the same server
binary on both sides. Test the actual pair of release builds separately.

```sh
python3 Unreal/trial.py server
DORBIT_TEST_PILOT_SERVER=build/ue59/standalone/Linux/DorbitServer \
  python3 -m unittest discover -s tests -p test_pilot_access.py -v
```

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
[flight simulation](Source/Dorbit/FlightCore.h) as the Unreal client and
loads a compact collision file generated from the same sector data. It has
no graphics dependency. This first experiment uses a private TCP protocol.
Epic's [Unreal Server target](https://dev.epicgames.com/documentation/en-us/unreal-engine/setting-up-dedicated-servers-in-unreal-engine)
requires an engine source build and remains a separate option to evaluate.

Choose one build path from a fresh checkout. The server needs neither
the engine nor any client art. It ships with the
[166 Map One collision shapes](Server/map1.colliders) as a small text file.
Both builds compile the [other four fields](Source/Dorbit/SectorGeometry.h) directly.
After changing Map One, run
`py -3.12 Unreal/trial.py export` and `py -3.12 Unreal/trial.py server-map`
to refresh that file, then run the test suite to compare it to the export.

- In Linux or WSL2 with Python 3.10+, a C++17 compiler and the OpenSSL
  development package (`libssl-dev` on Debian or Ubuntu), run
  `python3 Unreal/trial.py server` from the same checkout. The target needs
  the matching `libcrypto` runtime. Use this build for operator-issued pilots.
- To cross-compile a static binary on Windows, run
  `py -3.12 Unreal/trial.py server --zig C:\path\to\zig.exe` with Zig 0.14.1.
  This private test build lacks OpenSSL and refuses `--pilots`.


Copy both files from `build/ue59/standalone/Linux` to the same folder on
Linux. Run as an ordinary user. For a **disposable private test** start
the server from that folder with no arguments.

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

### Operator-issued pilots

For a trusted group, use the native Linux build and a new directory outside
the checkout and game installation. Stop the server before issuing files,
rotating tokens or backing up the directory. Run from the checkout root
as the Linux user that runs the server.

```sh
umask 077
data="$HOME/dorbit-issued"
files="$HOME/dorbit-delivery"
mkdir -p "$files"
python3 Unreal/Tools/pilots.py "$data" alex "$files/alex.pilot.json" --init
python3 Unreal/Tools/pilots.py "$data" sam "$files/sam.pilot.json"
cd build/ue59/standalone/Linux
./DorbitServer --pilots "$data"
```

Use `--init` once, with an empty directory. IDs use 1–32 lowercase ASCII
letters, digits, underscores or hyphens. The tool and server lock the same
directory. Back up the entire directory, including `pilots.access`,
`pilots.access.issued`, profiles and any pending trade. The registry holds
verifiers that can authenticate, so keep it and backups private. A missing,
malformed or group-readable registry blocks startup. Preserve any interrupted
`pilots.access.tmp` and recover the directory from a known good backup.
Keep issued and development profiles separate. The server refuses to open
an issued directory with `--profiles`.

Deliver **only the individual pilot file** through a private channel.
On Windows, save it in a directory restricted to that user. Launch from
PowerShell with the file path in the environment. Replace the endpoint
with the server's private address or a local tunnel.

```powershell
$env:DORBIT_PILOT_FILE = "$HOME\Dorbit\alex.pilot.json"
.\build\ue59\standalone\Windows\Dorbit.exe -FlightServer=127.0.0.1:7777
Remove-Item Env:DORBIT_PILOT_FILE
```

Restart the client to change files. A bad file or rejected login never
falls back to a test key. Offline play and the `play-pair` and `check-pair`
launchers ignore the variable. Use a disposable private server for pairs.
To replace a token, stop the authority, return to the checkout root and
issue a **new file** for the same ID. Restart with the same `--pilots` path.

```sh
python3 Unreal/Tools/pilots.py "$data" alex "$files/alex-new.pilot.json" --rotate
```

The old file stops working. Keep the replacement with the operator to
revoke access. Restoring a backup also restores old verifiers. Repeat
any affected rotations. The stable ID selects the same Unreal profile
across restarts and rotations. Never reassign it to a different person.

The JSON file has the Godot `id` and `token` format. A 256-bit random
token is encoded as 64 lowercase hex characters. The client uses OpenSSL
to compute HMAC-SHA256 over a fresh 32-byte nonce with the SHA-256 digest
of the token text as the key. Only the ID and proof travel in the versioned
TCP reply. A connection gets one attempt and five seconds. The first
login keeps its slot. The server sends no snapshots before success.
The transport and save files remain Unreal-specific. Use fresh credentials
for this game. There is **no server authentication or encryption**.
Use a trusted LAN or private VPN. Never expose this service publicly.

To run the native interoperability, rejection and rotation tests on Linux,
use a fresh build from the checkout root. Tests create temporary files and
start their own loopback server.

```sh
DORBIT_TEST_PILOT_SERVER=build/ue59/standalone/Linux/DorbitServer \
  python3 -m unittest discover -s tests -p test_pilot_access.py -v
```

### Check issued access in the Windows editor

Use only a fresh disposable registry, one synthetic pilot and a dedicated
native OpenSSL server. Forward it to `127.0.0.1` on Windows if needed. Keep
other clients off this server. After [first setup](#first-setup), set
`$first` and `$replacement` to absolute paths outside the checkout for
the two test files. Run each step separately and check its exit status.

```powershell
$env:DORBIT_PILOT_FILE = $first
py -3.12 Unreal/trial.py check --issued accepted --endpoint 127.0.0.1:7777

# Stop the authority, rotate this ID, then restart with the same registry.
# Keep the original file selected for this step.
py -3.12 Unreal/trial.py check --issued rejected --endpoint 127.0.0.1:7777

$env:DORBIT_PILOT_FILE = $replacement
py -3.12 Unreal/trial.py check --issued accepted --endpoint 127.0.0.1:7777
Remove-Item Env:DORBIT_PILOT_FILE
```

Each call builds the editor and runs one game on a private desktop with
a temporary user directory. The game has 45 seconds from pilot startup,
with a five-minute limit on the editor process. The accepted check verifies
a docked arrival, launch and station return. It reconnects and repeats
all three checks under a new pilot number and challenge. It then plays the menu click, laser, damage,
bell and first Roll Call briefing through UE's offline mixer. The check
decodes all 201 lines, interrupts the briefing for nine seconds and
requires at least seven seconds of speech after release. Look for peak
levels and active durations in `Unreal/Saved/Issued-*.log`. This checks mixed output without
speaker playback, live combat or manual input.

The rejected check requires a readable file and two different challenges.
Both connections must close after sending a full proof and before receiving
any snapshot bytes. A missing file, timeout or successful join fails the
check. The protocol gives no reason for closure, so use the accepted runs
on both sides of the rotation to check the setup.

### Check issued access in the Windows package

Build the Windows Development package and native Linux authority from
the same revision. Repeat the [editor sequence](#check-issued-access-in-the-windows-editor)
with a fresh disposable registry and synthetic files. Run one command at
a time and check each exit status.

```powershell
$env:DORBIT_PILOT_FILE = $first
py -3.12 Unreal/trial.py check-package --issued accepted --endpoint 127.0.0.1:7777

# Stop the authority, rotate this ID, then restart with the same registry.
py -3.12 Unreal/trial.py check-package --issued rejected --endpoint 127.0.0.1:7777

$env:DORBIT_PILOT_FILE = $replacement
py -3.12 Unreal/trial.py check-package --issued accepted --endpoint 127.0.0.1:7777
Remove-Item Env:DORBIT_PILOT_FILE
```

Each call launches just the issued flight from a clean copy on a private
desktop with a temporary user directory. The process limit is ten minutes.
The same 45-second flight deadline and receipt checks apply. Inspect
`Unreal/Saved/PackagedIssued-*.log` for the two dock receipts and the click,
laser, damage, bell and speech levels on each accepted run. Add `--installed DIRECTORY`
to repeat against a [matching installed release](#standalone-windows-build).
Its logs stay in the corresponding `Installed-*` directory. Run plain
`check-package` separately for the gallery and guest restarts.

### Check menu sessions

Use the [issued editor setup](#check-issued-access-in-the-windows-editor)
with a fresh disposable Linux authority and a synthetic pilot. Keep real
files and other clients off this server. Set the file paths privately in
PowerShell. Run the commands one at a time and require exit code zero.

```powershell
$env:DORBIT_PILOT_FILE = $first
py -3.12 Unreal/trial.py check --session accepted --endpoint 127.0.0.1:7777

# Stop this test server, rotate the pilot and restart the same registry.
# Leave the revoked file selected for one attempt.
py -3.12 Unreal/trial.py check --session rejected --endpoint 127.0.0.1:7777

# Start watching for a new log before launching this last check.
$env:DORBIT_PILOT_FILE = $replacement
py -3.12 Unreal/trial.py check --session lost --endpoint 127.0.0.1:7777
Remove-Item Env:DORBIT_PILOT_FILE
```

For **lost**, record the existing `Unreal/Saved/Session-lost-*.log` names
first. Watch only the new file from this run. When the game flushes
`LogMenuSession: Display: DORBIT_SESSION_LOST_JOINED`, promptly stop **only
the disposable server process** using its recorded PID. Keep the editor
and any tunnel running. Require `LOST` followed by `RESUMED_OK`. The client
never stops the server. It has 60 seconds from pilot startup and the editor
process has a five-minute limit.

Each check builds the editor and uses a private desktop, temporary user
directory and fresh automation guest. It flies forward, presses F7 and
selects Private multiplayer, the loopback port and Connect. A successful
login must enter flight and receive a new command acknowledgement before
F7 and Disconnect or the server stop. Rejection requires a closure after
the complete proof and before any snapshot bytes. The protocol gives no
reason for closure. All three checks require the connection form, the
same paused guest at its original position and velocity, then continued
motion after Resume guest flight.

For a rendered M2 reconnect, use the funded **test** setup below in a
fresh directory. Skip issuing the partner. Keep the automation-only
marker and use `--test-pilots`. Set `$first` to the absolute path of the
private synthetic file on Windows. This check spends 50 CR once. Start
each run with a new pilot.

```powershell
$env:DORBIT_PILOT_FILE = $first
py -3.12 Unreal/trial.py check --session rejoin --endpoint 127.0.0.1:7777
Remove-Item Env:DORBIT_PILOT_FILE
```

The editor has 90 seconds from pilot startup and five minutes overall.
It buys 100 Pulse II rounds, plots M2 with Alt+M, follows with P and
jumps with J. Tab locks a visible patrol ship. The check holds W and
Space through F7, Disconnect, Connect and Enter flight. It requires a
new connection at M1, reset selections, five matching visible patrol
models, 17,950 CR and the purchased rounds. Both the predicted and authoritative
ship must stay still for 12 acknowledged inputs. A fresh W press
must move both before the second disconnect and guest resume.
Inspect `RejoinM2.png`, `RejoinM1.png` and the new `Session-rejoin-*.log`
under `Unreal/Saved/`. This uses simulated controller input on the
private desktop and a planned disconnect.

For the trade check, use a **new disposable registry** so the first
pilot can offer one credit and the second can offer two. From the Linux checkout root issue
two synthetic pilots and mark only this new store for automation.

```sh
umask 077
trial=$(mktemp -d)
data="$trial/store"
python3 Unreal/Tools/pilots.py "$data" first "$trial/first.json" --init
python3 Unreal/Tools/pilots.py "$data" partner "$trial/other.json"
mkdir "$data/automation-only"
cd build/ue59/standalone/Linux
./DorbitServer --test-pilots "$data"
```

Keep other clients off this server. Privately transfer only the two
disposable files to Windows. Set `$first` and `$other` to their absolute
paths outside the checkout and game installation.

```powershell
$env:DORBIT_PILOT_FILE = $first
$env:DORBIT_TRADE_PILOT_FILE = $other
py -3.12 Unreal/trial.py check --session trade --endpoint 127.0.0.1:7777
Remove-Item Env:DORBIT_PILOT_FILE, Env:DORBIT_TRADE_PILOT_FILE
```

The editor opens two issued connections. It presses F8 and 1, waits for
the second pilot to see the invitation and presses F7 before reading the
reply on the first connection. It then invites again, has the partner join
and confirms a one-credit offer on the first pilot only. Inspect
`Unreal/Saved/Trade.png` for the confirmed offer. F7 must cancel
both trades while the menu stays open. Each cancellation needs matching
receipts from both pilots.

The same check returns the first pilot to the berth. Simulated controller
input selects Trade, invites the second pilot, offers one credit and
confirms. The second connection counters with two credits. This must clear
the first confirmation. After both sides see the updated terms, Y confirms
again. Inspect `Unreal/Saved/TradePreflight.png` for both offers. B cancels
and returns to the same berth row. The partner then invites, offers and
confirms before disconnecting. The check verifies the disconnect notice
state and closes the panel. Only one side confirms in each exchange.
Both wallets and profile revisions must stay unchanged during these trades.
Disconnect must explicitly close the issued connection before guest play
resumes.

### Connect two pilots

Start the server and wait for `DORBIT_SERVER_READY`. For a **single PC** use
this command from the checkout. It opens one game window and connects a
second copy of the packaged client as an automatic wingman.

```powershell
py -3.12 Unreal/trial.py play-pair --endpoint 127.0.0.1:7777
```

The wingman uses Unreal's null renderer and skips the sector and mesh
loads. It follows the pilot through normal flight commands and can get
separated by obstacles. It stays behind when you jump. Close the game to
stop both clients. The launcher
uses 1920 × 1080 output, 70% internal resolution, a 512 MB texture streaming
pool and reduced shadows, indirect lighting and reflections. These settings
apply only to the local pair. Solo graphics are unchanged.

For **two people**, run this command on each PC with the server's private
address. Each PC renders its own view.

```powershell
.\build\ue59\standalone\Windows\Dorbit.exe -FlightServer=127.0.0.1:7777 -windowed -ResX=1152 -ResY=648
```

The first two pilots launch side by side. Check the pilot number and the
count of pilots in your sector in the HUD. Move with WASD, Q/E, Shift, V,
X and the right mouse button. Reset and tour shortcuts are disabled while
connected. A lost connection triggers a retry after one second. Rejoining
starts a fresh flight on M1 with a new pilot number and the same active
ship and inventory. Pending flight commands are discarded.

For the wire and pair checks, start a fresh disposable server for each run.
Only these scripted checks, the isolated journey and crew checks and
explicitly funded test pilots use a starting balance of 18,000 CR.
From the Linux binary directory run the following commands.

```sh
test_store=$(mktemp -d)
mkdir "$test_store/automation-only"
./DorbitServer --test-profiles "$test_store"
```

For a funded issued test, create a **new disposable** registry with the
operator steps above, then create an empty `automation-only` directory
inside it and start with `--test-pilots` instead of `--pilots`. The two
test modes require this marker. Ordinary modes reject it. Never add the
marker to an existing player store. Restarting a test server or connecting
again leaves saved balances unchanged.

The first Windows command selects the endpoint for the wire tests.
They cover fragmented commands, sequence validation, steering limits,
stopping after input loss and reconnects.
The two-Scout test checks separate laser and rocket locks, stale requests
and a shared kill. The pair test
runs the same player and headless wingman on private desktops. It deliberately disconnects the player once, rejoins, captures
the formation from the player's camera, checks that both clients observe
both ships travel at least 15 metres, then checks both pilots buy and fit a second laser, defeat a Sentinel
together and each receive 750 CR. Each client must receive a Pulse event
and an active rocket from the other pilot. Look for `remote_pulse=1` and
`remote_rocket=1` in both hunt receipts. The player then returns by autopilot.
The check verifies the server saw a stopped ship at the station and measures
the player frame rate during approach, combat and return. Use only a disposable server for this check. Logs and `Formation.png` go under `Unreal/Saved/Pair-*`.

```powershell
$env:DORBIT_TEST_ENDPOINT = '127.0.0.1:7777'
py -3.12 -m unittest discover -s tests -p test_unreal_server.py
py -3.12 -m unittest discover -s tests -p test_player_trading.py
# Optional timed shipment and longer flight to the radiation boundary
$env:DORBIT_TEST_LONG = '1'
py -3.12 -m unittest discover -s tests -p test_unreal_server.py -k test_refine_delivery
py -3.12 -m unittest discover -s tests -p test_unreal_server.py -k test_repair_after_radiation
Remove-Item Env:DORBIT_TEST_LONG
py -3.12 Unreal/trial.py check-pair --endpoint $env:DORBIT_TEST_ENDPOINT
```

### Compare a clean link with delayed delivery

Use a fresh disposable loopback test authority and separate private profiles
for each run. Both checks retain the planned reconnect, formation capture,
shared hunt and server-confirmed return. The network profile applies to the
two packaged clients. Additional Python traffic pilots keep normal timing.

```powershell
py -3.12 Unreal/trial.py check-pair --endpoint 127.0.0.1:7777 --network baseline
# Restart the disposable authority with fresh profiles.
py -3.12 Unreal/trial.py check-pair --endpoint 127.0.0.1:7777 --network impaired
```

The impaired run adds 120 ms round trip with up to 30 ms variation split
between both directions. Each 37th command and 37th snapshot adds an 80 ms
stall to model TCP retransmission. Later records wait in order. This models
a stalled stream without discarding bytes. Login remains immediate and a
disconnect clears delayed data. Delay injection only runs in a loopback
pair check. For a repeatable CPU test run the flight_network rule suite.

Use `-DorbitNetStats` in a client command line to show timing in flight.
ACK measures prediction through server acknowledgement, including the
server queue and snapshot interval. Jitter smooths absolute deviation
from the 50 ms snapshot interval. Pending counts predicted inputs awaiting
acknowledgement. Correction measures position change after replay. Snaps
count large smoothing resets within one ship life. Projection is the
remote motion estimate in milliseconds. Remote gap is the largest residual
distance after interpolation this frame, in metres. The headless wingman
does no interpolation. Compare `DORBIT_NETWORK` summaries in the pair logs
for the mean ACK, worst jitter, peak backlog, largest correction, visual
gap and simulated stalls since the last login. For a nonzero peak,
`DORBIT_CORRECTION` reports the first snapshot with that maximum. Compare
`ack_delta` and `tick_delta` since the preceding snapshot. More acknowledged
commands than simulation ticks indicate discarded inputs. Fewer can mean
the server repeated prior input. Pending and speed are measured after replay.

The rendered player's `DORBIT_PAIR_START` window runs from rejoining to
confirmed movement. It includes the formation screenshot. `DORBIT_CAPTURE`
measures elapsed time from the successful screenshot request through
verification, which can span several frames. Compare both with the later
`DORBIT_PAIR_FPS` window from confirmed movement through return.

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
with the station, solid rocks and other fixed obstacles. When the input
queue fills, the server leaves subsequent commands in TCP. After two seconds
with excess input, it can combine movement and steering samples once every eight
ticks. It keeps two in reserve and preserves dodge,
weapon and station commands. A backlog beyond the 120-command replay
history ends the connection. Ships can pass
through each other. On the first run, graphics pipeline compilation can
slow startup or delay shutdown. The client predicts its own movement, replays up to two seconds of
unacknowledged input after correction and smooths the model and camera over
120 ms. Corrections above 10 m snap. Remote ships ease toward positions projected up to 50 ms ahead. The
v33 protocol uses 128-byte inputs and 12,616-byte snapshots. After the v31 gate part and
closure record, 2,160 bytes carry the targeted path and recent sector weapon fire. At 20 Hz
this adds 43,200 bytes per second per connected pilot. The observer sees the latest Pulse,
single rocket and launcher volley per ship, including the fired round and live rocket positions.
The owner retains all pending trajectories. Only the owner sees remaining inventory. Rebuild both
ends together, including clients using issued pilot files. Back up profiles before upgrading.
The last 28 snapshot bytes describe the owner's stored controller settings,
adding 560 bytes per second at 20 Hz. Profile v22 writes 5,532-byte records
and reads v1 through v21. Previously fitted controllers retain their settings.
Unfitted copies in older saves use purchase defaults. Pre-v21 profiles
start with Premium off. Pre-v20 pilots start without the four utilities. Gear from before v19 starts
at factory level. Existing pilots keep their equipment,
campaign, Roll Call jobs, gate stocks and active hunts with their original terms.
Pre-v17 profiles start with empty survey records. Pre-v18 profiles have no recovered memories. If a trade is pending,
[recover it](#recover-a-trade) with the original build before upgrading.
On startup the server recovers trades, then reads all saved pilots to reconstruct the shared
facilities. A corrupt server profile stops startup. Restore the directory
from backup before continuing.
The encounter and uncollected boxes reset on server shutdown.
Saved inventory persists. The server
does not read or write Godot ledgers or saves.

## Play through the editor

After the first setup, run this from the checkout root in PowerShell.

```powershell
py -3.12 Unreal/trial.py play
```

The game starts at 1920 × 1080 in fullscreen. Use `py -3.12 Unreal/trial.py play --small` for a 1152 × 648 window. The Unreal Editor's **Play** button also starts the trial. The scene is built at play time, so the editor opens on an empty map.

| Action | Control |
| --- | --- |
| [Flight menu and controls](#flight-menu) | F6 or Esc in free flight |
| [Configure cockpit](#cockpit) | F5 in free flight |
| Activate a quickslot | 1 through 0 or click a slot in free flight |
| Thrust, reverse, strafe | W, S, A, D |
| Down, up | Q, E |
| Steer | Hold right mouse and move |
| Boost | Shift with thrust. Boost resumes above one energy. |
| Cruise drive | Hold V with thrust outside gate arenas. Release to brake. Shift takes priority. |
| Evasive burst | X with strafe or climb, default right. Costs 25 energy with a 2.5 s cooldown. |
| Target the visible contact closest to the pointer (screen center while steering) | Tab. Click a ship to select or empty space to clear the lock. |
| Release the lock and browse patrols, interceptors and fleet attackers | Y |
| Toggle tracking lasers | Space |
| Cycle Pulse I through IV | T |
| Fire a Kite at the selected contact or change its type | F to fire, K to cycle |
| Load a Rook launcher or fire the loaded salvo | G, then G again. O cycles Rook S and H. U unloads. |
| Cycle services, armory, Foundry, research, extras, generators, lasers, shipping, cargo, boosts, shipyard, campaign, Roll Call and hunts | Tab while services are open |
| Hide or restore the HUD | H |
| Orbit the active ship for a closer look | C, then C or right mouse to return |
| Toggle the offline AI wingman | Backspace, in flight or docked |
| Cycle local markers, then clear the selection | Alt+N in flight or in the flight journal, N in the gallery. Includes active defense emitters, gates, facilities, commissioned beacons and discovered survey sites. |
| Cycle other sectors, then clear the destination | Alt+M |
| Open the sector map | M, F4 or click the radar. Tab switches between the local chart and Connected Maps. |
| Open the discovery journal | N |
| Change radar range | Minus or plus, including the numeric keypad |
| Approach a live combat lock | A new lock replaces the route. P approaches to about 20 m. Press P again to cancel. Shift+P reselects a live lock after plotting another destination. |
| Follow the marker or cancel autopilot | P. With no marker, follow the tracked job, then the campaign, then home. |
| Jump through the nearest gate | J within 50 m, with services closed |
| Use a [local relay](#reclamation-and-local-relays) | J within 65 m of either online endpoint, with services closed |
| Open or close the campaign journal | L. Up and Down browse messages. End returns to the latest mission. |
| Open or close Roll Call | Page Up. Up and Down select a job. 3 tracks, switches or pauses. |
| Follow a plotted Roll Call site or cancel autopilot | Page Down when the green marker offers a route |
| Approach the campaign site or its next gate, or cancel autopilot | Z in flight |
| Dock at Outpost 01 or launch | Enter |
| Repair while undocked | R. Outpost service costs up to 15 CR. Beyond 120 m, start or stop a fitted Mender. |
| Open or close services | B or I. Esc or Back closes. Click the bottom tabs to switch pages. |
| Trade with another connected pilot | F8 opens the trade panel. F8 or Esc closes and requests cancellation. |
| Sell cargo, buy a Tern I laser, fit it, buy 100 Pulse I rounds | 1, 2, 3, 4 in services |
| Accept or abandon the Sentinel hunt | 5 or 6 in services |
| Open the shipyard | 7 in services |
| Open the [hunt board](#hunt-board) | 8 in services. Up and Down select a target. Right cycles active hunts. |
| Open Galaxy Gates | 9 in services |
| Open [Engineering](#engineering) | 0 while services are open |
| Close the standalone window | Alt+F4 |

## Cockpit

Open **F5** in flight. Tab changes pages, Up and Down select a row,
Home resets the current page and Esc or F5 saves and closes. Online
flight continues while you edit. Changes are local to this computer
in `DorbitUE/Cockpit.ini`. Scripted flights ignore that file.

- On **Controls**, press Enter, then a flight key, mouse side button,
  middle button or number pad digit. Assigning a key already in use
  swaps the two commands. Esc cancels a binding. Menu keys stay reserved.
  Boost, steering, cursor and nearest targeting, repair, autopilot, jump
  and discoveries are also configurable. To reassign left click or Shift,
  choose a free key first. Those two inputs stay reserved for pointer
  actions and modifiers when unbound. Shift plus the autopilot binding
  follows a target. Alt plus the discoveries binding cycles local markers.
  Service panel and open chart commands keep their own controls.
  Inside the chart use Tab for local or connected maps, N for the
  discovery journal and H to close the chart and hide the HUD. Use
  the assigned in-flight HUD key to show it again.
- On **Quickslots**, use Left and Right to choose ammunition or an action.
  You can also drag an action from the picker onto a slot, click a slot
  and then an action, or drag between slots to swap their contents.
  Dropping outside the strip cancels a drag.
  Delete clears a slot. The last row rotates the strip. A shortcut uses
  the same supplies and cooldowns as its regular command.
  During flight, click **+** beside the bar to use an action directly.
  To change a binding on the fly, click **+**, a slot, then an action or
  **Empty**. Click outside to close. Assigning an action leaves the current
  selection alone. Selecting laser ammunition with a lock starts fire.
  Flight continues while you edit, including autopilot and automatic fire.
- On **HUD layout**, choose an instrument in the list or preview. Drag to
  move it or drag its bottom-right corner to resize it. The reticle stays
  centred. Space toggles snapping. Shift with arrows moves a panel and
  Left or Right resizes it. On a controller, use the D-pad to select, the
  left stick to move, the right stick up or down to resize and X for snap.
  Click the visibility button or press Enter or A to show or hide a panel.
  **Later** means it appears as the campaign progresses. Select **Later**
  to show it now. Home or Y restores the default layout and story timing.
  H still toggles the entire HUD by default.
- On **Graphics**, use Left and Right to adjust quality, VSync, render
  scale, shadows, post processing, effects and flight HUD size. Selecting
  a window resolution switches to windowed mode. Borderless fullscreen
  uses the desktop resolution. The engine can limit window and render
  sizes to the device. Changing overall quality clears individual quality
  overrides. Use Left, Right, Enter or A for frame rate presets, or type 0 or 30 to 1000
  and press Enter to accept. Zero removes the cap. Esc cancels typing.
  Home or controller Y resets quality and individual effects to High,
  disables VSync, removes the frame cap and sets render and HUD scale
  to 100%. Window mode and resolution stay selected. Changes take effect
  when the panel closes. Unreal also saves applied settings on exit.

## Radar and sector map

The radar, destination and key hints appear at Survey Run. Press **M**
to open the chart sooner or enable a panel early in **F5 → HUD layout**.
The target readout appears at First Contact or when you lock a target.
The return route in radiation remains visible even with Destination off.

The flight radar starts at 500 m. Forward is up. A short stem above or below a contact indicates
height. Amber rings mark your destination and combat lock. The range
steps are 250 m, 500 m, 1 km, 2.4 km and 8 km.

On **M**, drag to rotate, use the wheel to zoom around the cursor and
press **Home** to reset. The amber circle marks the radiation boundary.
Distance rings centre on your ship. Point at a marker to see its
name, distance and relative height. Click a marker or row to select it,
or use **Up**, **Down** and **Enter**. Wheel over the list to browse.
**M**, **F4** or **Esc** closes without changing your selection. Opening the
map cancels automatic fire and the current route. Flight continues.

A warning appears within 120 m of the radiation boundary. Outside, the
compass and bearing temporarily point 50 m inside the sector while the
HUD reports exposure time and damage as a percentage of maximum hull per
second. Your selected destination returns on re-entry.

After selection, press **P** to approach. Hostile selections also
set the combat lock. Automatic fire stays off until you enable it.
You can follow a local pilot or the wingman. A lost contact, death,
rescue, sector change or disconnect ends tracking. Speed and drift
objectives require manual flight. A Roll Call sling approach stops
95 m short so you can boost through. On the network chart choose a
destination, use **P** for each leg and confirm each jump with **J**.

## Flight menu

Press **F6** to see the controls and change settings, even with the HUD
hidden. **Esc** also opens the menu in free flight. If a route or panel
is active, Esc cancels the route or closes the panel first. F6 over
services returns to the same panel. While trading, close the trade with
F8 or Esc before opening the menu. Closing a trade requests cancellation.

Use **Up / Down** to select a row and **Left / Right** to adjust it.
Click the arrows or a switch to change it with the mouse. **Enter**
activates the selected row. Choose **Return**, press **F6** or press
**Esc** to leave. Release held flight controls and mouse buttons to resume.
Opening the menu stops automatic fire, cancels autopilot and releases
steering. **Flight continues in solo and online play.** Check hull and
shield in the menu before staying there in combat.

- Mouse sensitivity runs from 10% to 300% in 10% steps. The default 100%
  keeps the original response. Invert vertical look reverses pitch only.
- Master volume starts at 100%, effects at 70%, engine and ambience
  at 40% each and music at 30%. Mute preserves the individual levels. Night mode softens damage, shield breaks and explosions.
  The engine generates filtered noise for thrust, menu clicks, laser fire,
  rockets and damage. Shield hits, breaks and explosions pan left or right
  relative to the ship and become quieter with distance.
- Reduce motion stops ship banking, speed zoom and automatic camera orbit.
  HUD contrast adds a dark background to flight readouts. Show FPS adds
  a frame rate reading to the flight HUD.
- Scroll with the mouse wheel or use Up and Down for the additional
  options. Red-green and blue-yellow palettes change contact markers,
  map and radar pins, objectives and ship gauges. Either palette enables
  extra symbols, which you can toggle separately. Message size runs
  from 100% to 160% for story transmissions, radiation, rescue and order
  messages. Solid messages adds opaque backing to these captions.
  Hit shake adds a short camera roll when damaged. It starts at zero
  and Reduce motion disables it.

Changes apply immediately and save to `Flight.ini` under the client's
`DorbitUE` folder. This is `%LOCALAPPDATA%\DorbitUE` for the packaged
game and `Unreal/Saved/DorbitUE` for editor play. The local pair launcher
uses the player's own user directory. Settings stay on the device across
guest and connected flights. A save failure appears in the menu.
Unattended checks and headless wingmen skip the player's settings and
audio. The existing offline wingman toggle still uses GameUserSettings.

## Story radio

The receiver follows your campaign, Roll Call jobs and discoveries.
Open the journal with **L** or Roll Call with **Page Up**. Select a row,
then press **Home** to replay it. Press Home again to stop the replay.
The journal also plays local archive entries with **5–8** and the
recovered memory with **9**. The server supplies progress and the client
chooses the matching recording.

Open **N** in flight to browse all five sectors. Select a recovered memory
or archived signal to read its report. Click **Listen**, press **Home**
or use **X** on a controller. Repeat to stop. You can listen to a record
from another sector without travelling there.

Campaign captions wait while the HUD is covered. Long exchanges advance
through numbered pages. Messages received behind a panel appear in order
after it closes, even with speech off.

A background worker reads and decodes each requested line.
Automatic dialogue waits while you are docked or have a panel open.
An interrupted line starts over when you resume flight. A completed
objective clears its old briefing once you have seen it on the HUD.

Use **−** and **+** on either page to change the speech level in steps
of ten percent. Zero silences the receiver. The F6 mute setting applies
to speech too. Journal text stays available with sound off.

## Campaign

The gold marker leads to the current objective. Press **L** for the briefing,
reward and radio log. Use **Z** to approach the site or the next gate on its route.
For a drifting field, autopilot hands back control inside the field.
Match its motion with short strafes to finish scanning. At a speed
checkpoint, autopilot stops 40 m outside the ring to give you a run-up.
Cross each route ring in order, at the indicated minimum speed when shown.
A completed ring survives a restart. Leaving a scan field, losing alignment
or disconnecting clears the current scan timer.

1. Fly to Comms Check, Survey Run and Ring Scan. Stay inside the scan field
   for five seconds. Follow the gold bearing to a Scout. Lock it with Tab
   when visible and press Space to fire. Contribute damage to two Scout
   kills and then a Sentinel kill. Release cruise outside protection for a Scout intercept.
2. Recover the recorder and collect ten new units from alien drops. Leave
   space in the hold. Keep five Cinderite for Beacon Parts. Return within
   120 m of Outpost 01, slow to 8 m/s or less, wait five seconds after a
   hit and press **L**, then **1** to deliver. Scan the approach beacon.
   Accept any hunt with B then 8. An active hunt also counts.
3. Follow the journal through Foundry, Research and Shipping. Start the
   Basic upgrade before upgrading a collector. Wait for the core to finish
   or rush it. Only successful new orders count. If a returning pilot has
   already reached a module or research limit, the chapter skip remains
   available.
4. In the prologue or Chapter 1, **2** in the journal reviews a skip.
   Press **Shift + 2** to confirm the displayed chapter or **L** to cancel.
   Skipping pays the remaining rewards once. Leave room for the credits.
   Foundry materials and research points stop at their storage limits.
5. Use **Alt+M** to select the destination sector shown in the journal and
   **P** to reach the next gate. Jump with **J** within 50 m. Repeat
   until you arrive. For AIM scans, face the hub within 12 degrees. Quiet
   scans require 3 m/s or less and idle lasers. At the final transceiver
   in Last Light, face the ark for a private call or the return gate for a
   public broadcast. Hold within 20 degrees in silence for six seconds.
   Changing channels restarts the timer. The completed choice is permanent.

**First Contact** and **Field Test** bring one Scout at a time to M1.
Leave station and gate protection, release cruise and keep a clear view
ahead. The Scout holds fire for four seconds. Allow three seconds between
dispatches. Patrol Scouts count too.

At 17 later objectives, closing within 150 m can trigger a radio warning
and one or two interceptors. Contacts 06 and 07 share the sector with the
five patrols. **Tab** or click to lock, then fire as usual. You can also
finish the objective under fire. Pilots approaching the same mission
share its surviving group. Contributors split bounties and anyone with
room can pick up the cargo. A retreat or defeat ends the encounter.
Rescue, a jump or reconnecting cannot repeat the same site wave in that
session. An unpaid introductory Scout can try again after the delay.

Guest and connected campaigns use separate profiles. A fresh campaign pays
355,200 CR, 53 research points and 50 each of Emberglass and Jadesteel
before limits, orders and other earnings. The gallery and automated guest
upgrade check retain their original routes and balances.

## Reclamation and local relays

Open **L** to see your approach beacon, the five shared facilities and
your survey chart for the current sector. Use **Alt+N** to select a site and
**P** to approach it. Close the journal to fly.

The approach dish near Outpost 01 lights green for you after **Light the
Beacon**. The sector's travel beacon is a separate arch. Aegis Array starts
rebuilding after **First Light**. Finishing **Long Distance** brings the
array online and opens the arch for everyone on that server. Guests build
their own network. The other four sectors have their own campaign unlocks.

Press **J** within 65 m of either online endpoint to arrive at the other
one, facing the sector centre and stopped. Wait two seconds between jumps
and five seconds after attacking or taking a hit to use a local relay.
Only the sector gates take you to another map.
Jumping cancels any pending trade. Galaxy Gate arenas have no survey
sites or local relays. Return to M1 to resume your survey.

Each sector has four survey signals. The first is marked. Archiving a
signal reveals the next, and passing within 680 m can uncover another.
An online Aegis extends detection to 1,050 m in every sector. Hold within
42 m for three seconds at 15 m/s or less. At the second and fourth sites,
point within 20 degrees of **AIM**. At the third, stop firing lasers and
slow to 3 m/s or less. A broken lock or reconnect restarts the timer.

Each sector also hides a **lost memory**. Archive any two local signals
to reveal a clue in **L**. Cycle **Alt+N** to Memory search area and press
**P** for a rough fix. Inside 465 m, look for rotating gold fragments
and watch the range. Inside 135 m the HUD marks the cache. Fly within
20 m at any speed to recover it, even before you find the clue. Each
pilot can recover each memory once, for 2 RP and 2,000 CR times the
sector number, up to the normal caps. Revisit **L** in that sector to
read its log. Each memory cuts [engineering](#engineering) credit fees by 5%, up to 25%.

Survey all four sites to fly repeat circuits at an online facility.
Follow the next stop in **L** through two samples and a return to the hub.
Every two completed circuits across all pilots jam that sector's relay.
Any pilot can restore it by holding within 42 m of the **local beacon**
at 15 m/s or less for three seconds. Only the first successful repair
earns the reward. Your chart, circuit progress and earnings stay private.

On M1, each new archive pays 1,000 CR, a completed circuit pays 12,000 CR
and a repair pays 5,000 CR. Multiply those amounts by the sector number
on M2 through M5. Each event also pays one research point, or two for
the fourth archive in a sector. Wallet and research caps still apply.

## Defend Outpost 01

Finish or skip the prologue and Chapter 1 to join the defense. Completing
Chapter 2 commissions the M1 hub for everyone on that authority. With a
defender connected and no Galaxy Gate run open, the first warning arrives
after 20 minutes and subsequent warnings after an hour. Guest play follows
the same rules. Closing the authority drops any unfinished assault.
Use **B**, then **0** to [engineer fitted gear](#engineering) during the
warning or between waves. Laser upgrades stack with resource boosts against
the fleet. Only damage that removes shield or hull earns wave credit.

1. Resupply during the three-minute warning. Return to M1, close services
   and press **Enter** to launch. If nobody launches within another minute,
   the fleet passes by. Docking, repair and the protected berth stay open.
2. **Alt+N** cycles Alpha, Bravo and Charlie. **P** flies to the selected
   emitter. The HUD marks threatened lanes with **>**. On M1 the defense
   appears above the selected destination, leaving campaign and scan cues visible.
   During autopilot it moves to the right to preserve route guidance. Use **Y** to browse
   bearings, **Tab** or a click to lock, **Space** to toggle lasers and
   **F** or **G** for rockets. Stop the bombardment before all three fail.
   Each surviving emitter regains 25% of full integrity between waves.
3. Clear the Scouts, the Sentinel push and the Heavy wave. On wave four,
   break the Harbinger shield, switch to its orbiting drones, then destroy
   the exposed hull and any remaining escorts. The barrier absorbs all hits.
4. If the fleet wins, the M1 local relay jams for ten minutes after the
   result clears. To restore it sooner, hold within 70 m of each emitter
   at 15 m/s or less for six seconds. Any pilot can help. Sector gates
   and permanent construction are unaffected.

Each wave counts up to five nearby defenders at launch. Deal at least
one quarter of an equal damage share to earn that wave. The four waves
pay 15%, 20%, 25% and 40% of 60,000 CR, 4 RP and 5,000 Pulse IV on victory.
Defeat or withdrawal pays a quarter of earned credits only. Ordinary combat
bounties are separate. The wingman cannot enlarge waves or earn event credit.
If all defenders disconnect, the fleet freezes for two minutes before
withdrawing. Rejoining the same authority restores earned wave credit.

## Fly with the offline wingman

Guest flights start with **WINGMAN-BOT / AI** enabled. Press **Backspace**
to send it home or call it back. The game remembers this switch in your
local settings. The violet marker points to the bot and the right side of
the HUD shows its range, hull, shield and ammunition. For human pilots,
[connect to a flight server](#connect-two-pilots).

The escort flies ahead of your right wing, follows you through sector
gates and local relays and docks when you dock. If a launch spot is blocked it tries the
other side, then waits for room if necessary. It engages aliens within
400 m of you and defends itself. Watch for its laser as you leave the
protected area. Aliens can shoot it down. It relaunches after eight seconds
with a fresh Waymark and ammunition.

**Hit the target yourself to earn a reward.** If the bot finishes your
target you still get the full bounty and hunt credit. Fly within 12 m to
collect the box. A kill by the bot alone gives no reward or drop. The bot
cannot take cargo or spend your rounds.

## Roll Call

Press **Page Up** in flight or at the station. Pick any of the three jobs
with Up and Down, press **3**, then close the board. Green bearings take
priority while tracking. Your campaign and active hunts still progress.
Switch or pause with **3** to keep finished steps. Only one job listens
for flight activity at a time. Your board and recordings are private.

* **One Breath Left** starts in M1. Press **Page Down** to approach the
  ferry transponder. Stay within 32 m at 10 m/s or less for one second.
  Follow the range, direction and flashing pulse by hand. The receiver
  pans toward the boat and pulses faster as you close in. Below 85 m the
  lifeboat appears on the HUD. Hold within 32 m for four seconds at the
  same speed limit to seal the sleeve.
* **The Graveyard Shift** takes place in M2. Follow the bright ring and
  use Shift with thrust to cross its plane at 50 m/s or more. The five
  rings count in order. If a pass is too slow, turn back and cross from
  the other side. A rising sound confirms a pass and a falling sound
  warns of a slow crossing. The dim rings show the rest of the course.
* **The Empty Choir** takes place in M3. Visit the three named bells to
  play four notes. First and last match, Keel is second and Crown cannot
  start. Hold for one second within 36 m at 10 m/s or less. A hollow note
  keeps the accepted notes. Move to a different bell after each success.

Both solo and connected pilots can fly all three jobs. Press **Page Down**
to approach the next gate shown on the HUD. Jump with **J** inside 50 m.
Repeat for each leg. Completed steps survive sector changes, rescue and reconnects.
An interrupted hold starts over. After the last step, return to Outpost 01
in M1. Page Down can fly the final approach. Slow to 8 m/s or less within
120 m and wait five seconds after a hit. Open the board, select the job
and **press 1 or 2 twice** to confirm a permanent outcome. Switching jobs
or closing the board cancels the first press. You can decide a paused job
without losing your current tracking.

| Job | Choice 1 | Choice 2 |
| --- | --- | --- |
| One Breath Left | File her testimony, 6,000 CR and 1 RP | Give her a new name, 3,000 CR and 2 RP |
| The Graveyard Shift | Send the convoy, 12,000 CR and 2 RP | Keep the passage secret, 6,000 CR and 3 RP |
| The Empty Choir | Connect the families, 20,000 CR and 3 RP | Silence the bells, 10,000 CR and 4 RP |

Both rewards must fit. Make room and retry if needed. Reopen the board to
read recovered transmissions and each outcome. Resolve all three cases for
the last entry, then revisit the bells to see your memorial.

### Compare hulls and equipment

The Shipyard preview rotates when you drag the ship. Use the wheel to zoom
and End to reset. The right stick rotates and zooms, and Y resets. Switching
hulls keeps current hull points up to the new capacity. The comparison
excludes temporary boosts on both ships.

On Lasers and Generators, select a model and a slot. The preview includes
research, current boosts and the highest level available in storage.
If no copy is stored it estimates a factory model. A replacement needs
two separate orders. Store the fitted item, then fit a stored copy.

Engineering compares both permanent paths before the first upgrade.
Review the next charge, the cumulative plan and the Foundry inputs per
unit. Selecting a different copy, path, preview level or controller
order consumes that input. Buy on a separate press after the new quote
appears. A preview of +6 or higher still requires three surveys to reach it.

### Station pointer controls

From the berth, click **Services** and choose a page along the bottom.
Select a row, adjust quantities on the right and review the total before
buying. Buttons that turn amber and say **Confirm** require another click
within five seconds. **Back** returns to the berth or flight.

Drag a laser or generator from the model list to a slot to fit the best
stored copy. Drag a slot back to the list to store its contents. For a
specific copy, select a slot and **Inspect copies**. Use **Previous** or
**Next** to browse the workshop, choose a path and preview the level.
Select a Foundry module directly to upgrade it. On Boosts, select a cargo
type and quantity to preview the new reserve and remaining cargo.
Replacing a boost discards the old reserve.

**Extras** opens repair gear and utilities. Fit **Quartermaster** for
automatic Pulse restocking or **Regulator** for boost refills. Both can
spend resources automatically. Assign either in the **F5** shortcut editor
to switch it in flight. **Not fitted** means this hull lacks that controller.
**Pending** lasts until the authority replies. Check the station receipt
and the updated **On** or **Off** state before retrying.

## Engineering

Press **B**, then **0** while docked or in flight. **Up** and **Down**
browse fitted gear on the active hull, parked hulls and stored copies.
**Left** selects the first path and **Right** the second. Buying +1 makes
the choice permanent for that copy. **1** buys only the next level.
**3** cycles the preview through +10 without spending anything. The table
shows current holdings, next price, total to the preview and any shortfall.

| Item | Left, per level | Right, per level |
| --- | --- | --- |
| Laser | Power adds 0.4% base damage | Hunter adds 0.6 percentage points against aliens |
| Shield | Capacity adds 0.4% shield | Recovery adds 0.4 percentage points to regeneration |
| Engine | Cruise adds 1% of its speed to normal and boost speed | Sprint adds 2% of its speed to boost only |

A Tern I or Ward I costs 250 CR, 2 Emberglass and 1 Jadesteel at +1
before discounts. The starter Ion costs 1,000 CR with the same materials.
The fee and these quantities scale with the new level. Sunsteel starts at
one unit for +4 and Violetite at one for +6, each rising by one per level.
Use [Foundry](#foundry) stock. Cargo in the ship does not count.
Archive **three hidden sites** to buy +6 or higher. Each recovered memory
cuts credit fees by 5%. A new owner can use a traded item at any level
and needs their own surveys to continue past +5.

Only fitted gear affects a ship. **2** on a stored copy fits it in the first
free slot at Outpost 01. The ordinary Lasers and Generators panels fit the
highest level available, preferring the left path on ties. Use **3** there
to store a fitted item. In F8, upgraded copies appear after factory models.
Review the path and level in both offer columns before confirming.

## Trade with a pilot

Connect two people to the same private server. Press **F8** in flight or
while docked, including on the Preflight screen. In Preflight, you can
also select **Player trade** or press **LT**. Closing trade returns to the
same screen. You can trade across sectors. The panel stops manual flight,
autopilot and automatic fire. The world keeps moving.

1. Select an available pilot with Up or Down and press **1** to invite.
   The other pilot opens F8 and presses **1** to join.
2. Select credits or a model with Up or Down. Left and Right remove or add
   one unit. For credits, hold Shift for steps of 100 or Ctrl for 100,000.
   End selects your whole wallet on the credits row. Home clears the draft.
   Press **3** to return to the last offer the server accepted.
3. Offer up to 12 stored lasers, generators, launchers or extras and any
   affordable credits. Fitted gear on every hull stays reserved. Press **1**
   to send changes. A pilot may offer nothing to receive a gift.
4. Review both columns and press **2** to confirm. Your controls lock.
   Changing either offer clears both confirmations. The second confirmation
   saves the exchange. Esc requests cancellation and closes the
    panel. F7 opens the main menu and also requests cancellation, even
    while waiting for an invitation acknowledgement.
    If the second confirmation reaches the server first, the trade
   completes. Check the result on the HUD before starting another trade.

Offers expire after two minutes without trade activity. Disconnecting,
losing a ship, changing ship life or inventory revision, or spending credits
needed for the offer cancels both sides. Flying outside the station
radius alone has no effect. Solo guests cannot trade.

### Recover a trade

Keep the Linux profile directory private, on a local filesystem supporting
hard links, directory sync and exclusive locks. Back it up as a whole with
the server stopped. The durable `trade.pending` contains both
sides of a trade or every winner of a gate victory before the first profile
changes. If saving fails, the server stops. Fix
storage access or space and restart **the same build** with the same
directory. It completes pending writes before listening. Reconnect and
check both inventories before repeating any interrupted request.

Never delete the pending record or restore just one profile. If recovery
reports a conflict or corruption, keep a copy of the directory and inspect
it offline. A second authority holding the directory lock also prevents
startup. The journal and temporary files contain private identity keys.

## Keep an upgrade

Fresh guests and server pilots start with **0 CR**, one Tern I and 10,000
Pulse I rounds. Existing pilots keep their saved balance.

1. Hunt Scouts, collect their cargo and complete contracts to earn credits.
   Use Y to browse bearings, then Tab or a click to target a visible Scout.
2. Return to Outpost 01. Use Alt+N for its bearing. Press Enter to dock within
   120 m at 8 m/s or less, five seconds after the last hit.
3. Press 1 to sell cargo. At 10,000 CR press 2 to buy a Tern I and 3 to fit it.
   Wait for confirmation between orders. Repeat the hunt if you need more credits.
   Enter launches your upgraded Waymark. B and I also allow trading away
   from the station. Fitting still requires station service conditions.

The packaged game stores progress under `%LOCALAPPDATA%/DorbitUE/` on
Windows. Editor sessions use `Unreal/Saved/DorbitUE/`. In either location
`Offline/guest.profile` is the guest and `Connections/` contains one private
key per server. Keep that key to resume. Never distribute it. The local pair
launcher provides separate user directories under `Unreal/Saved/LocalPair/`.
Automated checks use isolated test profiles. An invalid offline save stays untouched.
See [guest recovery](GUEST_RECOVERY.md) for read-only flight, the writer lock,
confirmed reset and restoring a local backup. A silent network loss can hold a key for 15 seconds before
the old session expires.

Guest ammo and boost consumption are saved together within 60 simulation
ticks. A crash can restore that last second of rounds or time. Normal
exit, station actions, cargo and credit changes flush immediately. The Linux
authority commits combat changes before broadcasting. Each pilot's disconnect log reports mean and
worst save times. Use a private test server with low-latency local storage.
A slow drive can stall the entire simulation.
To start a new pilot, close the game and move the old profile or key to a
private backup. Neither client nor server opens Godot data.

## Shipyard

Open services with **B**, then press **7**. The shipyard also follows
Boosts in the Tab cycle. Up and Down step through the twelve hulls. Left
and Right change column. Home highlights your active hull. Each entry
shows its price or ownership status. The details include research,
installed gear, cargo and the selected hull's boosts.

1. Select **Pinhole** and press **1** to buy it for 0 CR. You can own
   one of each model. Buying from flight leaves your current ship active.
2. Dock at Outpost 01, press **7** to reopen the shipyard, then **2**
   to switch. You can also switch in flight within 120 m of the outpost,
   at 8 m/s or less and five seconds after the last hit.
3. New hulls start empty. From the shipyard, press **Tab** three times
   to pass the journal and Roll Call and return to services. Buy a Tern I with **2** and fit it with **3**. Alternatively,
   store an existing laser on its original hull before switching, then
   fit that laser on the new hull. Enter launches the selected ship.

Cargo, fitted gear and boosts stay with each ship. Controller settings
travel with the copy when you store, refit or trade it.
Parked boost timers pause. Credits, research, ammunition and unfitted
gear are shared. Switching stops movement and unloads reserved Rook
rounds. Current hull and shield points carry over up to the new limits.
Energy and cooldowns carry over too. Launch and use **R** near the
outpost to restore missing hull and shield points.

The HUD names the active model and visible remote pilots' ships.
Each of the twelve hulls uses its own mesh and engine mounts. A ship
change updates the model for other pilots as well.

## Fly to a marker

Choose a marker with Alt+N and press P to engage. A selected marker
takes priority. With none selected, P looks for the tracked Roll Call job
or the current campaign site and plots the next gate for another sector.
For a hunt, P approaches a matching contact without locking it. For
a missing patrol or a manual job search it stays idle. With no route
objective P heads home. Autopilot plots around the
station and rocks, brakes at corners and uses cruise on long clear legs.
It aims for 50 m at Outpost 01, 45 m at defense emitters and 20 m at
ordinary markers, with one metre of stopping tolerance. Use
manual thrust, steering, boost, evade, cruise, Esc or P to take control.
Changing markers and opening services also cancel the route. If the HUD
reports a blocked route, steer clear of nearby solids before trying again.
Only ordinary flight commands go to the server. Arrival does not dock,
jump through a gate or spend credits.

## Travel between sectors

1. Launch from M1 / Outpost 01 and close services. Press **Alt+M** until the
   top of the HUD shows M5 / Last Light as your destination. The lower
   marker names the next gate, initially M2 / Outer Patrol.
2. Press **P** to approach that gate, or fly there yourself. Check the
   destination in the **J** prompt before jumping. J uses the gate within
   50 m of your ship, even if you selected a different route.
3. After the jump, the ship stops about 30 m inside the return gate.
   Gate protection extends 75 m. You must wait two seconds between jumps.
   Press P for the next leg and J at each gate. The shortest route to M5
   goes through M2 and M4 / Frontier. The marker clears on arrival.
4. To visit M3 / Debris Fields, select it from M2 or M4. To return home,
   select M1 on the network chart. On arrival, use Alt+N to select
   Outpost 01 and press P to approach the station, then Enter to dock.

**Alt+N** switches to local markers and clears the sector destination. Jumping
clears target locks, automatic fire and loaded or in-flight rockets.
The active ship keeps its damage, cargo, fittings and remaining boost time.
You can buy hulls while away. Return to M1 for switching, fitting and repair.
Ships, enemies and drops are local to each sector. Pilots elsewhere keep
flying and their sectors keep running. Rescue, reconnect and a new solo
session start you back at M1 with saved inventory. The unsaved tour stays
on M1. Assemble a [Galaxy Gate](#galaxy-gates) to open a shared arena
near Outpost 01.

| Sector | Direct gates | Contacts |
| --- | --- | --- |
| M1 Outpost 01 | M2 | Sentinel, Scout, Heavy |
| M2 Outer Patrol | M1, M3, M4 | Skirmisher, Raider |
| M3 Debris Fields | M2, M4 | Marauder, Warden |
| M4 Frontier | M2, M3, M5 | Ravager, Overlord |
| M5 Last Light | M4 | Needle, Grafter, Custodian |

### Light a sector

`SectorLighting.cpp` holds one light profile for each sector and rift. Arrival
sets the sun, sky fill, bounce, haze on the rock and tint of hull reflections
together. Haze and reflections reach the materials through the generated
`SectorLight` collection, so an older import needs `prepare` again.
M2 to M5 also have up to eight shadowless work lamps on their structures.
The rifts have none.

After changing a profile, run `check --catalog` and compare the contact
chase views and sector places with an earlier set. The stills show colour
and contrast. They do not measure frame rate.

### Check a route

Run `py -3.12 Unreal/trial.py check-package` on a fresh package. After
checking the guest save on restart, the test selects M3, M5 and M1 in
turn. It places the ship at each departure gate, simulates Alt+M and J, and
checks the selected route, visible sector, arrival gate, enemy roster, heading of the first outer-sector contact and saved fleet.
The path is M1 → M2 → M3 → M4 → M5 → M4 → M2 → M1. Look for
`DORBIT_ROUTES_OK jumps=7 map=0` in the return log and inspect
`Sector2.png` through `Sector5.png` in `Unreal/Saved/`.
After returning home the test also renders the Longspan fitting screens
with the last slot selected. Inspect `LongspanLasers.png` and
`LongspanGenerators.png`. The preview changes only the test HUD.

On Linux, `python3 -m unittest discover -s tests -p test_rules.py -k sector`
exercises flight between gates, collision and combat. With an empty
[test server](#connect-two-pilots) and `DORBIT_TEST_ENDPOINT` set, run
`py -3.12 -m unittest discover -s tests -p test_unreal_server.py -k test_jump`
to fly to the first gate, verify the pilots disappear from each other's
snapshots, reject an immediate return and reconnect at home.

## Ammunition and rockets

Fresh pilots also carry 100 Kite I rockets. Select a contact and press F.
Kites home on the current target life and have a two-second cooldown.
Their accuracy and damage vary by type. The newest rocket has a HUD marker.
Recent results group hits and rounds missed or lost, including rockets
still approaching a target when another shot destroys it.
The flight view draws each active round, including overlapping Kite
and Rook launches at different contacts, online and offline.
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
fly or disconnect while you wait. Each pilot can have one shipment in transit.
It goes to the ship active at dispatch, even if you switch before arrival.
Shipping identifies its destination and the shipyard marks the recipient.

The operator can enable **Premium** for an issued pilot who has already
joined. This halves the time for future standard shipments to one second
per unit with a 30-second minimum. Shipping shows the pilot's rate.
Changing the setting leaves the current order and express fees alone.

Stop the Linux server and back up the pilot directory. Sign in as the
server account that owns the profile. From the build directory, run
the following command using the same directory and ID you
used for access. Use `off` to restore the normal rate. Restart the server
with its usual arguments.

```sh
./DorbitServer --pilots "$data" --premium alex on
```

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
points by finishing any hunt. Each level spends one point and
the indicated Foundry materials. Turn off the Sunsteel Refinery while
saving the first 50 Emberglass and 50 Jadesteel. Turn it back on for
later levels, which also require Sunsteel and Violetite.

Finish all five levels of a skill to unlock the next one in that column.
A pilot can spend 30 points at once. **Shift + 2** resets the whole tree
and returns the points. The first reset costs 100,000 CR and the price
doubles up to the wallet cap. Materials stay spent. Check every hold before resetting
Cargo Compression. Unload cargo above each hull's base capacity and wait
for any shipment too large for its destination's base hold. Field Repairs speeds up a fitted Mender.

## Repair robots

Open B and press Tab four times for Extras. Buy Mender I (10,000 CR),
Mender II (64,000 CR) or Watchdog (1,000,000 CR) with **1-3**. Hold Shift
to buy a duplicate. At Outpost 01, **4-6** fit one robot and a controller.
Pinhole and Farreach have one base slot. Fit Junction first to use both.
Store the existing robot before fitting another. **7** stores the robot
and **8** stores the controller. **9** toggles a fitted Watchdog even in flight.
New Watchdogs start on. Use **Home**, pad **X** or **Next Watchdog**
to choose between stored settings before fitting with **6**.

Beyond 120 m from Outpost 01, press **R** to start or stop hull repair.
Keep moving if necessary. Firing or taking damage interrupts repair.
Wait five seconds after an attack or hit. Watchdog restarts a fitted
Mender automatically. A full hull takes 165 or 120 seconds before bonuses.
Station repair still applies near the outpost.

## Utility equipment

Open **B**, press **Tab** four times for Extras and use **Left or Right**
to switch between repairs and utilities. **Up and Down** select a utility.
Press **1** to buy, holding Shift for another copy. At Outpost 01, **2**
fits a stored copy and **3** stores it. The two controllers start off.
Press **4** to toggle the selected fitted controller even during combat.
With Quartermaster selected and fitted, **5** cycles its purchase between
Pulse I, II and III independently of the rounds you fire.

| Utility | Price | Effect |
| --- | ---: | --- |
| Stowaway | 1,000,000 CR | Doubles hold space before Cargo Compression |
| Junction | 600,000 CR | Uses one base slot and adds two extra slots |
| Quartermaster | 1,500,000 CR | Buys 10,000 rounds below 1,000 at 1,000, 5,000 or 10,000 CR |
| Regulator | 1,500,000 CR | Spends one cargo unit for each empty fitted generator group |

Each ship can fit one of each utility. Fitting fills base slots first.
Storing Junction returns items in its two extra slots to shared storage.
Sell excess cargo and wait for oversized shipments before removing
Stowaway, even indirectly. Parked gear stays reserved. You can trade
stored copies. **Home**, pad **X** or **Next stored copy** cycles through
available settings for the selected controller. Check the displayed switch
and Pulse tier before fitting or confirming a trade. An enabled controller
can spend credits or cargo as soon as the ship launches.

The authority checks the active hull once per second while alive and
undocked. Quartermaster skips a purchase if you cannot afford the whole
batch. Regulator checks shields first, using Violetite, Sunsteel or
Jadesteel in that order. Engines take Sunsteel or Jadesteel. Each unit
lasts ten minutes of simulation time. Existing boosts run to expiry.
Disabling Regulator leaves purchased time intact.

## Buying equipment

On Generators or Lasers, use **-** and **+** to adjust the quantity from
1 to 999. Hold **Shift** to change it by ten. **Home** resets to one.
**End** selects the largest affordable quantity up to 999, or one when
funds are short. Review the total and the balance or shortfall before
pressing **1**. One successful order adds the whole quantity to storage
as plain copies and charges the total once. Changing the page or model
or completing the purchase resets the quantity. Fitting and storing
still move one copy at a time. The Services shortcut buys one Tern I.

Upgrade clients and authority together. Previous builds treat equipment
requests as single purchases and may reject saves with larger inventories.
Keep pre-upgrade backups for rollback.

## Generators

Open B, then press Tab five times. Use Up and Down to select a model
and Left and Right to select a generator slot on your active hull. Press **1**
to buy the selected quantity, **2** to fit a stored unit into an empty slot at Outpost 01,
and **3** to return the selected slot to storage. The Ion is starter gear.
Ward IV drops as a Korrath Gate victory reward.

Vector engines change normal, boost, drive and evade speeds. Ward shields
add capacity and share incoming damage according to their capacity.
Ward Flux also increases regeneration. New shield capacity starts empty.
Less capacity discards excess charge.

## Lasers

Press B and Tab six times. Use Up and Down for the model, Left and Right
for a slot on your active hull. **1** buys the selected quantity, **2** fits a stored laser in
an empty slot and **3** moves an installed laser to storage. Services still
has the Tern I shortcuts. Each shot needs one Pulse round per installed
laser. With no lasers installed you can still fire rockets.

Tern IV deals 15% extra damage against aliens on that laser only.
Xeno Targeting adds a separate bonus to each laser's base damage.
Tern V drops as a Vashar or Sylith Gate victory reward.

## Galaxy Gates

In solo or on the private server, press **B**, then **9**, and use Up and Down to
choose a gate. Press **1** to accept its operation. Help kill a patrol on
the indicated map to guarantee a matching part in its loot. Look for a
large amber diamond in flight or an amber box on the chart. The label
names the gate. If one patrol has left several boxes, part boxes appear
first. Fly within 12 m to pick up parts even with a full hold, up to 999
per gate. Active participants on that map get pickup priority.
Parts use no hold space. Additional parts drop by chance in M2 through
M4, including after the operation pays its one-time cache. Assembling
resets a completed operation.

| Gate | Operation | Parts to collect | Cache | Assembly | Waves | Victory |
| --- | --- | ---: | ---: | ---: | ---: | --- |
| Vashar | Signal Anomaly on M2 | 8 | 4 | 20 | 7 | 150,000 CR, 6 RP, 15,000 Pulse IV, 20% Tern V |
| Korrath | Siege Manifest on M3 | 10 | 5 | 24 | 8 | 300,000 CR, 10 RP, 25,000 Pulse IV, 20% Ward IV |
| Sylith | Relay Intercept on M4 | 12 | 6 | 28 | 9 | 500,000 CR, 15 RP, 40,000 Pulse IV, 35% Tern V |

Press **2** to spend parts and open one portal near Outpost 01 on M1 for
everyone. Press **3** to mark it and launch if docked. From another sector
the route marks each gate back to M1, then the portal itself. Press **P**
to approach each marker and **J** within 50 m to jump. The countdown
pauses while the arena is empty. The run ends after two empty minutes,
when all entrants run out of lives or when the session ends. Spent parts
are lost. The gate panel reports an empty arena or exhausted lives until
the next assembly.

The first wave starts after 12 seconds. The exit opens for eight seconds
between waves. Press **P** to approach it and **J** to return. There is no
safe zone inside. The offline wingman waits on M1 until you return. Cruise is disabled
inside all three arenas. Ordinary thrust, boost and evade remain available.
Radiation starts at 1,200 m. Each pilot has three lives.
Death or leaving the server during combat costs one. If a wingmate keeps
fighting an enemy you damaged, you still share its bounty and kill credit
during and after rescue on M1. Docking, jumping or disconnecting ends
that claim. Rejoin using the same key to keep your remaining lives.
Clear the last wave, including enemy escorts, to pay every connected
entrant. The arena closes 90 seconds later and returns remaining ships to M1.

Arena enemies use the imported fleet catalog. The three rift skies
have distinct landmarks. Run state and loose loot stay in memory.
The Linux server journals all winners together before publishing a gate
victory. It records each final volley, prize and rare item result in the
same private pending file used for [trade recovery](#recover-a-trade).
After a storage failure, preserve the full directory and restart the same
build once storage is healthy. Recovery finishes the original payout before
login. A failure before journal publication pays no winner. The arena
itself does not resume.

## Hunt board

Press **B**, then **8** while docked or in flight. Use **Up** and **Down**
to choose a target, **5** to accept and **6** to abandon the selected run.
**Right** jumps to the next active hunt. **Tab** returns to services, where
5 and 6 still act directly on the Sentinel hunt. Close with B or Esc.

Track up to **three different targets** on the HUD. You can accept any
offer from any sector. Travel to the patrol listed on the board and
damage a matching ship before it dies. Each connected contributor gets
one kill toward their hunt, even during rescue. The normal bounty splits
among contributors and a single cargo box drops. Loot pickup gives no
hunt progress. An unassisted bot kill gives neither progress nor loot.

| Sector | Target | Kills | Credits | Research points |
| --- | --- | ---: | ---: | ---: |
| M1 | Scout | 3 | 900 | 1 |
| M1 | Sentinel | 2 | 4,500 | 2 |
| M1 | Heavy | 1 | 30,000 | 4 |
| M2 | Skirmisher | 4 | 6,000 | 2 |
| M2 | Raider | 2 | 10,500 | 3 |
| M3 | Marauder | 4 | 18,000 | 3 |
| M3 | Warden | 2 | 31,000 | 4 |
| M4 | Ravager | 3 | 42,000 | 4 |
| M4 | Overlord | 2 | 60,000 | 5 |
| M5 | Needle | 3 | 72,000 | 5 |
| M5 | Grafter | 2 | 85,000 | 5 |
| M5 | Custodian | 1 | 100,000 | 6 |

The final kill pays the full contract reward automatically on top of your
bounty share. A full wallet keeps that run pending in its slot until the
credits fit. Abandoning is free and forfeits its progress or pending reward.
Hunts survive ship changes, jumps and reconnects. You can repeat a paid
or abandoned hunt from zero. Spend points in [pilot research](#pilot-research).

## Tour

Pass `-DorbitTour` to the standalone game to use the original unsaved
four-laser Pulse II gallery. R resets this mode. Number keys are tour
stops here. Normal play reserves these keys for station services.

Press **H** for an unobstructed view. Each number places the ship at a new viewpoint with the drive stopped. You can fly away from any stop, orbit the ship with **C**, or follow a waypoint with the HUD on.

1. Follow the cyan runway lights toward the two towers. Ten sleds work the loading bays and twelve remain parked.
2. Follow the clear corridor between the basalt cliff and the wreck. The 24 physical asteroids use the original collision spheres. Decorative banks and chips dissolve close to the camera and around the pilot's line of fire.
3. Approach the broken frigate and look for the surviving deck lamps and coolant escaping through the hull.
4. Fly through the animated gate aperture. The unsaved tour stays in M1.
5. Inspect the Aegis Array before reconstruction. Use **N** to find the four survey records or the approach relay.

## Hunt the opening Sentinel

In an ordinary flight, find a Sentinel on **F4** and approach until it is
in range. Leave the 120 m protected area around Outpost 01 and press
**Tab** and **Space**. In the fixed gallery the first Sentinel is ahead of
the berth. Solid cover stops both
lasers and the incoming lance. Listen for the wind-up and lock cues. When the dashed attack path
appears, change course or tap **X** to dodge. Strafe away from a charge
and climb or dive through a fan. Break a Custodian's line of sight with cover. Collect the cargo by flying within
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

Patrols choose clear homes on arrival in the world and after each kill.
All five can engage a passing pilot. Scout 03 covers one of the two deep
survey sites. Scouts charge along a locked line and stun themselves on
solid cover. Climb or dive to clear a Heavy's three bolts or an Overlord's
five. Each incoming bolt has its own marker until it hits or expires.

A patrol that loses its target or reaches its leash withdraws. You can
see the ship flying home, but it cannot fire or be locked while returning.
The fight ends without a kill, payout or drop. Reacquire the ship after
it returns inside its patrol area. Scripted flight checks use fixed
homes, and in the unsaved tour all five wait for a hit.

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
at 8 m/s or less and five seconds after the last hit.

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
[Dorbit at 8f50b76e](https://github.com/Timerk/Dorbit/tree/8f50b76e769fb73768279f92212e12c9fbff12d0)
into a temporary, shallow, sparse checkout. This is the Godot revision used by
the standalone trial. For offline use set `$env:DORBIT_SOURCE` to a local
Dorbit Git repository containing that commit. The exporter reads committed
inputs and leaves that working tree alone.

The import includes five sector plates, three arena plates, twelve ship portraits
and ten ammunition icons. Generated textures stay in the ignored trial.
The Harbinger and Shield Drone share their base geometry with the Overlord
and Skirmisher. Per-instance material settings select their assault paint.
Each player hull uses its own nozzle positions, plume profile and ion colour.

Headless Godot generates the flight meshes, material data, transforms and
collision shapes. The exporter tests them before copying the scene into
ignored `build/ue59/scene/`. Subsequent preparations reuse the cache until
the exporter or file inventory changes. Run `py -3.12 Unreal/trial.py export`
to force a fresh export or check the transfer without Unreal.

Preparation also reads 201 versioned spoken lines from
`assets/audio/radio/` at the same revision. [The bank builder](radio_bank.py)
selects only the dialogue filenames, checks the combined digest and
stages 9,569,688 bytes of Ogg Vorbis under the ignored
`Unreal/Content/Trial/Data/Radio/` directory. The package uses the same
data directory as the map. No raw recording belongs in this repository.
For a checkout with current scene assets, run
`py -3.12 Unreal/radio_bank.py` to prepare just the dialogue.

Preparation then builds the C++ editor target. The first run imports the
scene into `Unreal/Content/Trial/`. Allow time for shader compilation.
Keep manual work elsewhere. Run `build` separately after C++ changes.

### Sharing a workstation

Give each agent its own worktree. On Windows, install one copy of
[lane.py](../tools/lane.py) in a folder outside all checkouts and point
`DORBIT_LANE` at that same trusted script in every shell. It accepts
`label -- command [args...]` and returns the command's exit code, or 75
if the job could not start within three hours. The launcher owns the lock,
process checks, memory limits and queue. The helper requires this launcher
and never starts a second queue.

```powershell
$env:DORBIT_LANE = 'C:\path\to\lane.py'
py -3.12 tools/trial_queue.py --dry-run world prepare --then check --then check --catalog
py -3.12 tools/trial_queue.py world prepare --then check --then check --catalog
```

Each `--then` releases the slot and takes a new place at the back of the
queue. Other worktrees can run between stages. Keep this checkout unchanged
until the batch finishes. A failure cancels the remaining submissions.
Supported tasks are `prepare`, `build`, `check`, `package`, `check-package` and
`check-pair`. The usual trial launcher still controls private desktop runs
and timeouts. Submit the batch directly, outside any existing queue slot.

To share the tested Map One export, run `py -3.12 tools/scene_cache.py seed`
once in a prepared checkout. This uses about 655 MiB under
`%LOCALAPPDATA%\Dorbit\Scenes`. Queued `prepare` tries to restore this scene
before normal preparation. For a new checkout without a queue, run
`py -3.12 tools/scene_cache.py restore` before the usual `trial.py prepare`.
Each copy has independent files. Existing destinations are left alone.
No Unreal packages or editor state enter the shared cache.

Both operations check the exporter version, marker, inventory and a pinned
SHA-256 digest of file paths and contents before publishing the copy.
An unavailable or incompatible cache falls back to normal preparation
inside the queue. Direct `trial.py export` still forces a fresh export.
After changing the exporter, validate a clean export before updating
`EXPORT_KEY` and `SCENE_HASH` in [scene_cache.py](../tools/scene_cache.py).

#### What can overlap

Jobs start in ticket order. The tasks below run in stages. A job holds one
stage at a time and asks for the next when it gets there, so one checkout
can build while another renders. At most one job uses each kind of stage.
Headless and renderer stages also exclude each other, as do old checkouts'
headless and rendering checks. Editors share a Zen cache server that stops
with the editor that started it, even if another one still uses it.

| Tasks | Stages |
| --- | --- |
| `prepare`, `prepare --full` | Prepare, build, renderer if the import is out of date |
| `build` | Build |
| `check` | Build, headless, renderer |
| `check --headless` | Build, headless |
| `check --logic` | Logic |
| `check` with one of `--menu-pages`, `--preview`, `--menu`, `--catalog`, `--motion` or `--route-motion` | Build, renderer |

The prepare stage restores or exports the scene in headless Godot and
stages the voice bank. The material import needs the renderer. For example,
of two checks that render, the second builds while the first renders, then
waits for the renderer. A job keeps its checkout until it exits, so other
jobs for that checkout wait even between stages. Up to four jobs can be
under way, including those waiting for a stage.

Packaging, packaged checks, pairs, `play`, other options, waves and custom
scripts run alone from start to finish. This includes any wrapper around a
listed task, so benchmarks keep the machine to themselves. Call `trial.py`
or `scene_cache.py prepare` directly or through `trial_queue.py` to share.
Labels have no effect. See how a command is classified without joining the
queue:

```powershell
py -3.12 $env:DORBIT_LANE --explain -- py -3.12 C:/work/hud/Unreal/trial.py check --menu
```

Later jobs never pass one that has not started. Jobs that have started
finish their remaining stages first, so a waiting benchmark starts once
they are done. Among them, the earliest ticket gets a free stage first.
A later job can pass only while another job holds the stage the earlier one
needs. Once that stage is free, nothing later starts until the earlier job
has enough CPU and memory.

The launcher reads the checkout's launch code as text and compares it with
the versions listed in `REVIEWED`. It never imports code from a checkout.
Checkouts from before stages were added match `WHOLE`. Their builds and
single checks hold one role throughout and still overlap by role, but
`prepare` and full checks run alone. Update `trial.py` and
`quick_checks.py` together to use stages. A changed `trial.py` triggers one
full import in that checkout, as usual.

Checkouts with other launch code run alone, as do those with linked project
folders or a custom `UE_59_ROOT`. New code that starts a build or an editor
must call `quick_checks.stage` first. After changing the launch code, check
that the listed tasks still fit their stages, add the digests printed by
`--explain` and update the installed launcher. `prepare` also depends on
`radio_bank.py`, `export_scene.py` and `scene_cache.py`.

A joining stage needs its estimated CPU and memory from both the current
load and the budget measured before the first stage of the group. Two
logical processors and 6,000 MiB stay in reserve. If nothing else is running
and a stage cannot fit within these estimates, it runs alone under the
previous 6,000 MiB rule. An import is budgeted at 10,240 MiB, more than
other rendering. Each stage receives its own `DORBIT_WORKERS` limit
of up to eight, or less if you set a lower one. Builds keep the Unreal build
mutex. The estimates cannot guarantee peak memory use.

No job or stage starts while the game or an editor runs outside the queue.
Stages already running continue. A job waiting more than three hours for its
next stage fails with exit code 1. Unreal's own timeouts begin after the
wait. If a launcher is stopped, its whole process tree stops with it. A
shared task that fails also stops any leftover processes.

Tickets from both previous launchers work in the same queue. Their jobs
never overlap with those of this launcher, and hold back everything behind
them. Replace the installed file in one atomic step, at any time. Commands
already waiting keep the version they started with. Update the launcher
before the checkouts. An earlier launcher runs staged checkouts alone.

### Short feedback cycles

Use the smallest check that covers the edit. Keep the regular `check`,
packaged and visual acceptance runs before sign-off. The quick modes do
not validate a complete flight.

| Task | What runs | Prerequisites |
| --- | --- | --- |
| `check --logic` | First flight, service controls, station comparison, generators and station rules in a temporary directory | C++17 compiler only |
| `check --headless` | Editor build and the normal Dorbit automation report with NullRHI, stopping before the rendered flight | Prepared checkout |
| `check --preview` | Services, Shipyard, Generators and Lasers in one 1280 × 720 editor launch | Editor build tools and GPU |
| `check --menu-pages Cargo Extras Forecast` | Selected station pages in one launch, in the order given | Editor build tools and GPU |

Run `py -3.12 Unreal/trial.py check --logic` for one serial compiler job
without Unreal. On Windows it can find VS Build Tools through vswhere.
Use the workstation queue for editor tasks. For example, with
`DORBIT_LANE` set as above, run
`py -3.12 tools/trial_queue.py layout check --menu-pages Shipyard Armory Lasers`.
See `py -3.12 Unreal/trial.py check --help` for page names.

The editor preview needs no imported scene. It uses an in-memory pilot,
skips the scenery, ship mesh and flight icons, and freezes flight input.
The pilot has a running foundry with stock, active robots and queued orders.
The Forecast capture requires the HUD to have calculated production for
the selected resource.
Check the PNGs in `Unreal/Saved/Preview-<run>/` for layout. Use the full
menu and service checks to exercise navigation, save behavior and the
normal background. A preview never changes player graphics settings.

### Running independent jobs together

The shared launcher overlaps [compatible jobs](#what-can-overlap) as they
arrive. Use [trial_wave.py](../tools/trial_wave.py) for a planned batch
across trusted, independent worktrees. It submits one group at a time
through the same FIFO, and each group runs alone. Existing agents can continue using their current launcher.
Keep each named checkout idle and unchanged until the plan finishes.
Use absolute paths and save the plan outside the checkouts.

```json
{
  "jobs": [
    ["C:/work/hud", "check", "--menu-pages", "Cargo", "Boosts"],
    ["C:/work/rules", "check", "--logic"],
    ["C:/work/tools", "python", "test_import_cache"],
    ["C:/work/hud", "check", "--headless"]
  ]
}
```

```powershell
py -3.12 tools/trial_wave.py --dry-run C:/work/jobs.json
py -3.12 tools/trial_wave.py C:/work/jobs.json
```

The dry run estimates the next group. Admission uses a fresh CPU and RAM
sample after acquiring the slot. The Windows scheduler reserves two logical
processors and 6,000 MiB for other work. It admits up to four jobs, one per
checkout, with at most one renderer or headless editor, one explicit
build, one serial logic suite and three small Python suites. The latter
are `test_import_cache`, `test_agent_workloads`, `test_service_probe` and
`test_unreal_trial`. Unreal builds retain their normal build mutex.
Preparation, full checks, packaging and unclassified trial options run
alone. A build and a renderer together require 17,264 MiB free including
the reserve. On a 16 GiB workstation, run them in separate slots.

Both modes check that every requested Python suite exists before
starting. A dry run samples capacity once. If the first job cannot fit
in a live run, the scheduler waits one second and resamples, up to two
more times in the same slot. If it still cannot start, it reports the
shortfall, prints the remaining plan to standard error and exits 75.
Save that JSON to a new file and run it to skip completed groups.
The original plan always starts from the beginning.

Each job prints its checkout, arguments and exit code when it finishes.
If a job fails, its peers finish and later groups are cancelled. The
scheduler returns the first failing code in plan order. It never retries
a job that has already started, even if the job itself exits 75.

The scheduler sets `DORBIT_WORKERS` per child to limit build actions and
shader workers. Set a smaller positive value in your shell to lower the
ceiling. Direct runs leave the engine defaults alone unless you set it.
Admission estimates and worker limits cannot guarantee peak memory use.
Keep the existing FIFO's game and editor exclusions in place.

For repeated checks of a committed revision, dedicate one or more idle
worktrees to a pool. Prepare each once with the normal queued `prepare`
task. Add a top-level `"pool": ["C:/work/warm-a", "C:/work/warm-b"]`
to the plan and use `["@pool", "check", "--headless"]` for a job.
Only clean pool entries at the launcher's HEAD with current import
fingerprints and a verified radio bank qualify. Use an explicit path
to test uncommitted edits.
The scheduler never resets branches, copies packages or changes checkouts.
Keep pools private to one FIFO and refresh each entry after changing its
revision. Each consumes a separate checkout's build and import space.

### Iterating on materials

Run `py -3.12 Unreal/trial.py prepare` after each batch of edits. It compares
content hashes with the last successful import in this checkout. With no
changes it skips the import commandlet. A material or HLSL edit rebuilds
the affected groups while reusing textures and mesh slots. For example,
editing `sky.hlsl` rebuilds only `M_Orbit`. A shared Python helper can
invalidate several groups. Run the usual flight and visual checks afterward.

Changes to the exported scene, mesh importer, project configuration or engine
build trigger a full import, as do missing or modified outputs. The local
record lives in `Unreal/Saved/TrialImport.json`. Keep each worktree's scene,
packages and record together. Never share writable trial folders between
agents. If an import fails, correct the error and rerun `prepare`. To force
the full Unreal import, use `py -3.12 Unreal/trial.py prepare --full`.
This still reuses the Godot export. Use `export` first to refresh that too.

In `Tools/import_trial.py`, use `@effect` for standalone material builders
and `run_recipe` with a named factory for mesh materials. Keep calls to
helpers direct and shader filenames literal so the launcher can follow
dependencies. Keep mesh creation and slot selection in the full import path.

The packaged check also runs an automated guest hunt, sale, upgrade,
relaunch and process restart in the temporary package copy. It uses a
dedicated automation save. The journey opens the forecast, checks that
power controls are inactive there and buys a Frostspar collector robot.
It also refines cargo, sells ore, applies laser and engine boosts, and
checks replacement confirmation. It buys Pinhole, stores a Waymark
laser, switches ships and fits the stored laser. It saves `Forecast.png`,
`Collectors.png`, `Cargo.png`, `Boosts.png` and `Shipyard.png` under `Unreal/Saved/`.
After restart it checks the active Pinhole, the parked Waymark's lasers,
boosts and cargo, the shared ammunition and the robot with Solar off.
The returning pilot then jumps from M1 through M2, M3 and M4 to M5 and
back via M4 and M2. The check places the ship at each departure gate,
uses normal jump controls and saves `Sector2.png` through `Sector5.png`.
After the last jump, the check gives this automation guest 20 Vashar parts.
It assembles the gate from the services panel, marks the portal and moves
the ship to the departure point. It then jumps, waits for the countdown
and verifies the three active enemies in the first wave against the
visible ships. Inspect `Arena.png` for the arena scenery and wave display.

The check command runs Unreal automation tests and a bounded game on a private Windows desktop. It checks 24 rock collisions, two kills, boost, braking, camera and HUD controls, a respawn, reset and five tour arrivals. It checks the dimensions and freshness of nineteen 1920 × 1080 captures under `Unreal/Saved`. The flight test simulates the keyboard controls. Mouse handling, audible feedback and frame pacing need a hands-on playtest.

`Dorbit.Flight.Menu` checks saved settings with a disposable file. The
flight test captures `FlightMenu.png`, changes invert with the keyboard
and checks that thrust, waypoint and HUD actions stay blocked through
close and release.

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

### Mix and network verification

Use the issued-pilot check described above on a disposable account.
An accepted session measures the offline master mix one cue at a time.
Look for CLICK, LASER, DAMAGE, DRIVE, BELL, SPACE, MUSIC and THREAT.
MUTED requires silence. VOICE requires a held briefing to play after a
nine-second pause. A clean level alone cannot establish intelligibility.
The in-flight music uses overlapping original synthesized pads, with a
different pulse when threatened. Keep the existing radio bank separate.
