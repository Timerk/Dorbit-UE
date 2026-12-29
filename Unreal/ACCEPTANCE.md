# Migration acceptance record

[Phase 1 software](#phase-1-candidate) was independently accepted at
`7e9ebfa`. Human play checks and Phase 2 remain open.
The baseline is [PR 33](https://github.com/Timerk/Dorbit-UE/pull/33)
at `1c381bc`. It reproduced the tree of `f2f0d8a`. Its independent visual
decision covered supervised testing of selected views. The 16 m pose
demonstrated an arrival label only. Earlier completion claims are withdrawn.

Compare with [Godot main](https://github.com/Timerk/Dorbit/blob/5b57e1d5/GAME_PLAN.md),
the artwork and gameplay at `8f50b76e` and the separate
[controller change](https://github.com/Timerk/Dorbit/tree/b2c22a9b).
Use [the migration plan](MIGRATION.md) for individual features and
[the flight guide](README.md) for commands. Record the source revision,
build and test mode with each result. A staged check can prove a particular
transition. A rules test can prove a state change. Neither establishes that
a player can reach it through the ordinary interface.

## Phase 1 · Playable game

| Item | Evidence at 1c381bc unless marked otherwise | Remaining verification |
| --- | --- | --- |
| First launch, pilot introduction, pause and return | Packaged menu, guest and return checks, seven launches in total | Ordinary progression and controller equivalents |
| Steering, navigation, map controls, interruptions | [PR 34](https://github.com/Timerk/Dorbit-UE/pull/34), 5da1e3c. Editor input from 778 m to Alpha, D and mouse interruption on Bravo, P resumed. Each stopped at 45.98 m with ≥18.90 m conservative destination clearance. Two views, chart drag, 1.20× wheel zoom, reset and M4 route retained. | Reproduced both stops and interruptions in the packaged check below. This route does not establish avoidance of intervening emitters on arbitrary paths. |
| Controller | [Controls and limits](CONTROLLER.md) against Godot b2c22a9b. [PR 35](https://github.com/Timerk/Dorbit-UE/pull/35) merged 4146ea6 as a16ae59. The editor and packaged menu tests passed simulated pad navigation and retargeting. Moving the pointer alone restored the cursor. See the combined test build below. | Test physical identity, reconnect, pacing, partial thrust and controller-only play. |
| Campaign, story, radio and choices | Packaged guest commands completed 64 missions in order twice. Both endings and a restart at mission 47 passed. Staged crew and intercept, voice catalog | Verify the on-screen experience across the journey and accessible dialogue playback |
| Economy, progression, Foundry, fitting and trading | Staged packaged purchase, saved revision 20, engineering and utility purchases, Linux rules | The guest command test earns and spends from zero. Verify interface, reconnect, rollback and inventory reconciliation |
| Hunt, survival, ships and encounters | Packaged hunt, shields, damage, death and rescue, twelve gallery ships | Ordinary journey, every roster, recovery and loss evidence |
| Network, five sectors, gates and assaults | Seven staged jumps, arena, four-wave victory, defeat and relay jam | Each campaign path made 21 jumps. Verify all gate outcomes and reconnection away from home |
| Offline, multiplayer, settings and audio | Guest saves and wingman, issued sessions on earlier builds, one rendered client in pair runs | PR 40 below covers saved preferences, mixer levels and delayed sockets. Verify remote reconnection and audible clarity. |
| Install, update, rollback, migration and restoration | Synthetic baseline migration and restoration. At 07513dd all 41 files verified after update, rollback and reinstall on Windows. The reinstalled package passed all seven launches. Two v30 Linux builds with identical hashes passed issued pilot trade and restore. The import and rollback suites also passed in the emulated Linux guest with extra compiler time | Repeat with the next protocol and changed server. Keep the original profiles with their matching server for rollback |
| Acceptance | PR-level reviews only | Independent full-phase decision on the tested candidate |

### Phase 1 candidate

**Opus 5.6 accepted the Phase 1 software at `7e9ebfa`.** Both conditions
from the previous review were met. The [Linux discovery and asset job](https://github.com/Timerk/Dorbit-UE/actions/runs/52602011845/job/162770068120)
and [flight server job](https://github.com/Timerk/Dorbit-UE/actions/runs/52602011762/job/162770067854)
passed. The ten-client hunt also passed. After the Field Salvage change,
the rebuilt Windows package passed update, rollback and reinstall from
the earlier station services package, with 41 files verified per step.
The installed copy passed all seven launches.

The integrated gameplay revision is `f3bc0fa`. It includes the
[station services work](https://github.com/Timerk/Dorbit-UE/pull/41)
at `7e3cc00`. The table above records the earlier baseline. The checks
below supersede it where they cover the same scenario. Subsequent
revisions identify the specific checks repeated after changes.

Use matched v33 binaries. A snapshot grew from 10,428 to 12,616 bytes
including the combat cues and stored controller settings. At 20 Hz the
increase is 43,760 bytes/s per pilot before transport overhead. Commands
are still 128 bytes. A v22 profile takes 5,532 bytes. Keep the matching
pre-update stores and binaries for rollback.

- The [Godot comparison](MIGRATION.md) reproduced 508 samples. All 420
  movement samples agreed on discrete states. The maximum forward position
  difference was 1.321 mm. Of the other 88 samples, 86 agreed. The lifeboat
  hold completed one tick earlier in C++ and a synthetic single-tick
  teleport between bells advanced one tick later.
- MSVC ran both campaign choices to mission 64, including a restart
  after 46. Separate two-pilot tests cleared Vashar, Korrath and Sylith
  on ticks 56,176, 72,480 and 77,225 with seed 701. All six veteran
  profiles survived restart. These runs exercise simulated pilots.
- With continuous steering, a 30-tick input stall drained to two queued
  commands by tick 456 and a 90-tick stall by tick 1,056. The latter took
  about 15 seconds after delivery resumed. The worst correction while
  draining across the three stall tests was 1.187 m. A backlog beyond
  the 120-command replay history can disconnect that pilot.
- All 53 Linux **server build inputs** matched `f3bc0fa` byte for byte.
  The VM test bundle had earlier copies of the steering and flight
  sampling tests. Use CI for the complete committed Linux suite. The
  emulated Linux server (`edac4c6daa34` SHA-256 prefix) passed seven
  checks covering lost replies and restarts, exact Quartermaster refit,
  ordered bursts, sender-only overflow, an M2 purchase and reconnect,
  private trade and an issued upgrade from v31 (`1ef90b0`). The upgrade
  traded an engineered launcher, restarted on v33 and restored the
  original profiles with the v31 binary. A separate Linux journal test
  exercised all 1,023 nonempty subsets of stored controller settings.
  The utility test once timed out after 10 s waiting for a snapshot on
  an earlier build. The cause is unknown. The isolated rerun and the
  final binary passed with unchanged socket timeouts.
- The [synthetic rehearsal](SAVE_REHEARSAL.md) imported one guest and
  two server profiles, replayed two combat records and restored and
  repeated the import without duplicate grants. The Windows build used
  the existing local trial packages from `7e3cc00` with the same importer
  and identical 201 radio files. No generated content went into Git.
- All 17 Dorbit editor automation tests, flight, menu, crew and journey
  passed on Windows. The crew used simulated LB+Y to follow a job,
  cancelled it and selected the story route after jumping. The guest
  saved the upgrade and returned with 177 credits, 9,906 rounds and
  revision 20. Seven jumps completed. V and the simulated left stick
  click both left cruise off in Vashar with three active enemies.
- The Windows Development package passed the seven-launch check, both
  campaign paths and the preferences check. Alpha and Bravo stopped at
  45.98 m with 18.90 m minimum clearance. The defense test recorded all
  four waves, a victory, defeat and a 600-tick jam. A private installation
  from the archived Windows baseline (manifest SHA-256 prefix
  `f717e170200c`) verified 41 files at each update, rollback and reinstall.
- The [campaign cockpit check](README.md) captured 75 Full HD frames
  per route across six launches. Both pilots earned missions 1–46,
  resumed at 47, finished at 64 and reopened the final journal with
  779,912 credits at revision 77. The script controls the flight and
  requests journal entries and captions. This leaves an uninterrupted
  playthrough using ordinary input and listening to the dialogue open.
- The first station probe moved the pointer before the preview hull
  began turning. Revision `74e337c` changes only the non-shipping
  probe timing relative to the gameplay build. The rebuilt package
  passed at both 1920 × 1080 and 1280 × 720, with 13 captures per size.
  The on-disk guest had revision 11 and 20,000 credits after the laser
  swap, hunt, utilities, resource boost and flight shortcuts.
- The reinstalled gameplay package passed all seven launches. The
  separate station probe build also passed the 41-file update, rollback
  and reinstall from the local v31 station services package. Issued
  logins passed, failed with the old credential after rotation and
  passed again with its replacement. Both accepted launches decoded
  201 radio lines and measured 8.09 s of active speech over a 9 s hold.
- Editor-only tests corrected two assumptions. Funded trade pilots
  start airborne at life zero. Standard issued pilots launch from the
  berth and reach life one. Both advance one life on return. The
  Waymark is hull 1. At `18deb9e`, accepted, rejected and lost sessions
  recovered the parked guest. Two pilots cancelled an invitation and
  an offer, then exercised preflight trading, changed terms, renewed
  agreement, cancellation and partner departure. At `7d44f73` a pilot
  bought 100 Pulse II rounds, travelled to M2, acquired a visible target
  and disconnected holding W and Space. Rejoining in M1 retained the
  stock and 17,950 credits without movement, firing or stale targeting.
  Releasing the controls and applying fresh thrust moved the ship.
- Windows discovery at `4fee3d6` passed 117 of the 228 discovered tests
  and skipped 111, including the Linux-only rules. The updated test
  clock separates a missing capture from a stale one on Windows.
- Independent review by Opus 5.6 at `4fee3d6` found no blocking defect.
  Software acceptance was conditional on the Linux suite and ten-client
  check. The reviewer also identified a Field Salvage fallback to M1.
  Revision `005c0a2` uses the nearest cargo pin and waits in the current
  sector when there is none. The MSVC tracking test covered cargo,
  removal of the pin, hunt targeting and a tracked job taking priority.
- The first two-pilot runs overlapped other work. Both clients observed
  remote Pulse and rocket fire, earned 750 credits each and saw no
  position snaps. The server logged two over-budget ticks at baseline
  and five under impairment, including a 52.55 ms tick with one pilot.
  At full count the worst ticks were 22.51 ms and 9.34 ms respectively.

#### Multiplayer measurements

The ten-client test used one rendered player, one headless wingman
and eight TCP traffic pilots. All eight moved at least 15 m during
combat. Both combat clients saw remote Pulse and rocket fire, earned
750 credits each and the player returned to station. This was a local
emulated Linux server and a 1920 × 1080 client at 70% render scale.

An editor session overlapped the first completed ten-client run. Of
995 ticks at full count, seven exceeded the 60 Hz budget. The maximum
was 24.54 ms. Across the whole run ten exceeded budget and the worst
was 41.44 ms with one pilot. The measured 914 frames averaged 60.0 FPS,
p99 was 17.26 ms and none exceeded 50 ms. Two earlier startup hitches
peaked at 363.7 ms. The logs do not establish the cause of the overruns.

Both two-pilot repeats on the rebuilt package passed. The baseline
measured 1,017 frames at 60.0 FPS with 16.89 ms p99. With 120 ms delay,
30 ms jitter and periodic ordered stalls, 927 frames averaged 56.2 FPS
with 33.13 ms p99. Both peaked at 0.683 m correction with zero snaps.
Neither measured flight window exceeded 50 ms per frame. Each startup
had two hitches, peaking at 309.6 and 370.1 ms respectively.

At full count the baseline had zero overruns in 1,136 ticks and a worst
tick of 8.32 ms. The impaired run had three in 1,140, worst 22.55 ms.
Whole-run counts were one and five respectively, with peaks of 26.14
and 26.76 ms. Other work overlapped these runs. Use them as functional
evidence and repeat on an idle host before drawing performance conclusions.

#### Human acceptance

- Play the campaign without scripted commands, starting from a fresh
  installation and returning to a saved pilot. During Field Salvage,
  press approach without a selection before and after a cargo drop.
  Check that the ship stays in sector and then approaches the cargo.
- Verify physical controller identity, feel, focus loss, unplug and
  reconnect. Check that progression is possible using only the pad.
- Listen to speech and attack warnings during combat. Check whether
  the warning and visible lane give enough time to evade.

These are separate from Phase 2, internet performance, ten rendered
clients and the live release boundary below.

### Combined controller and campaign test build

[PR 36](https://github.com/Timerk/Dorbit-UE/pull/36) merged 07e475f as 07513dd.
Built the Windows package from controller revision `4146ea6` plus the
non-shipping campaign harness in this change. The harness adds a separate
unattended entry point. The controller checks used the regular menu path.
The editor and package both recorded `DORBIT_POINTER pad=0 cursor=1`,
followed by `DORBIT_MENU_OK` with both pad and retarget set. The package
also flew the two emitter approaches with the HUD, and ran all four waves
through barrier removal, victory, defeat and relay interference.

Run `py -3.12 Unreal/trial.py check-package --campaign` after packaging.
With patrol seed 701, both pilots reached Clear to Depart after 65,612
steps. A second process reopened each guest and took another 39,040 steps
through Open Channel. Each pilot used 21 jumps, survived eight rescues,
made 26 kills and finished in Watchpost with 779,912 credits and 92 RP.
Mission reports and the four fresh and returning completion markers are
in the two Campaign logs. Each checkpoint checks the on-disk campaign
position and balances. The simulated pilot reads the owner view and issues
flight and station commands directly. It does not navigate the menus,
listen to the dialogue or exercise a physical controller.

Use the [release rehearsal](RELEASE_REHEARSAL.md) for private staging.
The first reinstall met a directory lock after rollback. A bounded retry
and a regression test for restoration after a persistent failure were
added before the successful second run.

The separate packaged approach movie recorded 1,100 frames at 30 fps over
36.67 s of fixed simulation. Alpha and Bravo stopped on ticks 1,221 and
2,049. The capture includes diagnostic camera cuts for both side views.
Sampled frames show a change of position for the defense status at arrival
and high beacon brightness nearby. Check both again after visual work.
Capture overhead makes this run unsuitable for measuring frame pacing.

### Offline and discovery checks

[PR 37](https://github.com/Timerk/Dorbit-UE/pull/37) merged `2f1f8ce` as
`cf77cb3`. Recheck voice intelligibility with sound enabled and exercise
read-only and invalid profile notices on a disposable installed copy.

Use [guest recovery](GUEST_RECOVERY.md) with disposable profiles only.
The Windows multiprocess test verified single-writer access, read-only
flight, process termination, corrupt input preservation and reset backup.
The expedition test checks all 20 report entries. The editor menu run recorded escape cancellation, timeout, backup creation and docked preflight after a confirmed reset. Exercise the real menus
with `check --menu` and `check --crew`. The latter stages a recovered
M5 field log during a return visit in M1 with speech at zero.

## Phase 2 · Visual quality

| Item | Evidence at 1c381bc or preceding visual build d116329 | Remaining verification |
| --- | --- | --- |
| Flight HUD, maps and menus | Matched launch, chart, network route, discovery, selected emitter and defense scan | Input recovery and readability with active combat, navigation and controller prompts |
| Docks to combat | Chase and salvo clips, separate station and flight stills | One uninterrupted trip, matched views, geometry, surfaces, light response and motion |
| Sectors, stations and arenas | M1, M2–M5, first Vashar wave, five Roll Call sites | Multiple angles and play distances across the full route and all arenas |
| Ships and enemies | Mount and model inventory, twelve chase clips, combat samples | Multiple angles including underside, play distance, encounter and boss cues |
| Weapons, engines, shields, damage and destruction | Volley, side, close breach, debris and ordinary flight samples | Continuous HUD-on motion, separation, timing, attachment, contrast and occlusion |
| Performance | RX 590, 1920 × 1080 at 70% screen percentage, one rendered client, 60 FPS cap, headless wingman plus eight wire pilots for ten | See PR 40 below for short baseline and delayed runs. Measure the join and the subsequent flight separately on the final candidate. |
| Acceptance | Focused independent sample review only. No continuous 1× interval viewed | Fresh blind impression, prompted comparison, playback intervals, fixes and separate full-phase decision |

### Multi-angle baseline

The bay departure branch on top of `cf77cb3` recorded catalog run
`1798501848093894600` with `check --catalog`. All 191 unique 1080p
stills passed in the editor. A fresh reviewer recorded an independent
first impression before seeing the comparison brief. The undersides and
the approach and reverse pairs reveal more than the launch angle.

| Views | Observation and follow-up |
| --- | --- |
| 000–059 | Preserve the distinct hulls. In 025, 030, 035 and 045 the hotbar cuts into the engines. Recheck all twelve after camera adjustment. |
| 060–174 | Check small targets, especially 075 and 120, in active encounters. The isolated subjects have no radar entry. Check rear lighting, 134 underside, Harbinger and Shield Drone recognition in combat. Darken the radar label backing over M2. |
| 175–184 | Retain M1 and M2 detail. M3 and M5 have repetitive blockwork. M4 warning lights appear suspended between columns. Recheck with the same cameras. |
| 185–190 | Three distinct skies share the same exit. Inspect the arena identity in play and confirm the exit stays conspicuous. |

Use the [flight guide](README.md) to reproduce departure, approach
and boss captures. Keep visual receipts separate from motion judgment.
No real-time viewing interval has been verified for these sequences.

The first packaged take used the game sources at `33f9e60` with the
launcher assertions at `9dd29d4`. The simulated-input guest completed a
first kill in 876 frames (29.2 s). The staged boss take ran 480 simulation
ticks, 240 frames and eight volleys through all nine expected states. It
awarded victory and kept the HUD visible. Each frame decoded, with no
identical consecutive grayscale frames at 480 × 270. Sampled views include
the camera cut at 63, the roof turn at 101–120, the restored HUD at 127
and the boss's barrier, exposed hull and explosion at 52, 143 and 204.

The exterior turn passed close to the side building in the second berth
column. A 100 Hz calculation against station boxes put the pivot just
1.10 m from the roof and wall corner in slot 1. This was insufficient to
guarantee clearance for the whole fleet. Recheck the raised path using
`Dorbit.Flight.FleetArt`. It samples the exterior at 120 Hz in all ten
slots against all 166 shapes using the largest pivot-centred hull sphere.
It excludes the entire bay shot before 2.1 s, other players and the camera.
Recheck skipped launches, incoming warnings and the four longer chase
setbacks with the standard HUD.

### Revised exterior path

[PR 38](https://github.com/Timerk/Dorbit-UE/pull/38) at `87d49c6` passed the
editor flight suite, the 191-view catalog and the packaged hunt. The guest
launched and made a first kill in 876 frames. Reproduce with
`check-package --departure-motion` on a private desktop. This starts with
the prepared guest journey. The exterior test measured at least 4.52 m
of conservative hull clearance. A separate 1 ms calculation for the
review found 12.2 m or more for the exterior camera. The four larger hulls
now clear the quickbar in the idle chase view. Check banking and boost,
the interior cut and moving neighbours in play. The packaged approach and
boss recordings above were taken before the revised launch path.

### Shared rewards and issued pilots

The v31 integration tests use synthetic stores and pilots only. See
[the protocol notes](MIGRATION.md#issued-flight-and-arena-settlement).
The Linux rules tests cover equipment quantities and recovery before
publication and partway through paying three pilots. A conflicting
profile stops replay. The Vashar socket test starts with enough parts to
assemble once. It visits the active wave three times, reassigns the old
berth to another pilot, spends the last life and verifies the loss after
restart. These staged tests passed using the proposed sources in an
emulated guest with extra compiler time. Its init process exited after
the three successful results and triggered a guest shutdown panic.

[PR 39](https://github.com/Timerk/Dorbit-UE/pull/39) at `0f289e6` passed both
Linux jobs. The editor build passed all 15 flight tests and the menu check.
With the same game sources, issued login, launch, return, key rotation,
disconnect, server loss and two trade cancellation paths passed in the
editor. The mixer registered 8.09 s of voice in the 9 s sample and decoded
201 radio entries. Output intelligibility still needs listening.

The two equipped synthetic Vashar pilots began with zero parts, earned
the stock, assembled once and cleared seven waves. Their 21 snapshots
include both pilots' balances after a fresh load. The Linux rules test
uses the shared store. It runs in process without rendered clients.

With the updated release test on the same binaries, two Linux tests
passed in 189 s under emulation with extra compilation time. The v30
server at `1c381bc` had SHA-256 prefix `b7c77903b30d`, the v31 server
at `1ef90b0` had `6a44467ff81e`. The two commits on the v31 side differ
only in tests. Synthetic guest and server imports, a trade, restart,
restoration of the pre-update checkpoint and rollback passed. The old
server uses the reference login implementation. The v31 bridge correctly
refused a v30 challenge in the first attempt. Verify the Windows swap
and packaged login separately.

### Flight settings and diagnostics

[PR 40](https://github.com/Timerk/Dorbit-UE/pull/40) at `24e100e` passed
17 editor tests, the editor flight, menu and crew, seven packaged
launches and the two-launch packaged
[preferences check](README.md#check-saved-flight-preferences). Windows
test discovery ran 105 tests and skipped 102. The packaged guest accepted
a W/H swap, mix changes, a 117 FPS limit and the 130% HUD. Reload verified
the remapped controls in flight. The four Survey pictures then staged
mission 2 on the frozen pawn with ten slots and 160% captions. At 115%
and 130%, keyboard and controller hints appeared between the dial and
target below all ten slots. In the 130% views a distant contact card sat
inside the objective panel, in a gap between text. Recheck that area
when changing individual instrument sizes.

The reset test configured a transient Unreal settings object at 30 FPS,
Low quality and 50% scale. Reset restored High, full render scale, no
cap and VSync off without changing the window. A separate cockpit
round trip verified that those choices survive reload. Both editor
and packaged crew tests recorded the first local waypoint selected by
Alt+N in the open flight journal. This used simulated keys.

Issued login passed twice and rejection passed once on disposable accounts.
Both accepted runs recorded the effects, drive, space, music and threat
cues, silence while muted and 8.09 s of active speech after a 9 s hold.
The radio bank decoded 201 entries. Verify speech by ear, hardware
controller input and display-mode transitions separately.

Use the [pair checks](README.md#compare-two-and-ten-pilots) with separate
fresh servers. The v31 authority ran in a local Linux VM under emulation.
Its 56 build inputs matched `1ef90b0`. One packaged client rendered
1920 × 1080 at 70% screen percentage, nominally 1344 × 756, capped at
60 FPS. Another was headless. Ten pilots included eight additional TCP
peers. The pair runs had sound disabled. The impaired run included
120 ms nominal delay, 30 ms jitter and periodic ordered stalls.

| Pilots | Network | Frames | p99 ms | Mean ACK ms | Max correction m | Ticks at full count | Worst tick ms |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 2 | Baseline | 1,021 | 16.89 | 73.21 | 5.467 | 1,142 | 11.43 |
| 2 | Impaired | 1,063 | 16.86 | 280.42 | 1.367 | 1,210 | 5.56 |
| 10 | Baseline | 1,013 | 16.88 | 75.35 | 6.150 | 1,088 | 12.36 |

All three short windows measured 60 FPS with no frames above 50 ms
and no snaps. Full-count ticks stayed within the 60 Hz budget. The full logs,
including startup and departure, recorded 1, 1 and 0 overruns respectively. The earlier baseline at `5482f76` reached
6.150 m of correction. Compare ACK advances against elapsed ticks before
drawing conclusions about the smaller peak under impairment. These runs
do not establish internet performance or multi-client rendering cost.

## Release boundary

Use only private desktops and isolated copies with artificial pilots.
Production credentials, live profile ownership, live backups, host cutover,
signing, distribution and deployment remain separate operator work. No
live installation or player data is required for this record. Keep captures,
test logs and build archives outside Git. Keep reproducible procedures here.
