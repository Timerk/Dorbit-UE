# Migration acceptance record

Both phases are **open**. The baseline is [PR 33](https://github.com/Timerk/Dorbit-UE/pull/33)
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
| Steering, navigation, map controls, interruptions | [PR 34](https://github.com/Timerk/Dorbit-UE/pull/34), 5da1e3c. Editor input from 778 m to Alpha, D and mouse interruption on Bravo, P resumed. Each stopped at 45.98 m with ≥18.90 m conservative destination clearance. Two views, chart drag, 1.20× wheel zoom, reset and M4 route retained. | Repeat in package. This route does not establish avoidance of intervening emitters on arbitrary paths. |
| Controller | [Controls and limits](CONTROLLER.md) against Godot b2c22a9b. The bounded menu suite uses simulated controller and pointer input. | Test physical identity, reconnect, pacing, partial thrust and controller-only play. |
| Campaign, story, radio and choices | Staged crew and intercept, campaign rules and voice catalog | 64 ordered missions, persistence and both endings, separate rules and UI evidence |
| Economy, progression, Foundry, fitting and trading | Staged packaged purchase, saved revision 20, engineering and utility purchases, Linux rules | Earn and spend through ordinary play, reconnect, rollback and inventory reconciliation |
| Hunt, survival, ships and encounters | Packaged hunt, shields, damage, death and rescue, twelve gallery ships | Ordinary journey, every roster, recovery and loss evidence |
| Network, five sectors, gates and assaults | Seven staged jumps, arena, four-wave victory, defeat and relay jam | Ordinary cross-sector progress, all gates and reconnection away from home |
| Offline, multiplayer, settings and audio | Guest saves and wingman, issued sessions on earlier builds, one rendered client in pair runs | Candidate persistence, settings, audio output, disconnect and rejoin, adverse network |
| Install, update, rollback, migration and restoration | Staging on prior builds, synthetic save tests | Isolated candidate rehearsal with digest checks, server and guest reload |
| Acceptance | PR-level reviews only | Independent full-phase decision on the tested candidate |

## Phase 2 · Visual quality

| Item | Evidence at 1c381bc or preceding visual build d116329 | Remaining verification |
| --- | --- | --- |
| Flight HUD, maps and menus | Matched launch, chart, network route, discovery, selected emitter and defense scan | Input recovery and readability with active combat, navigation and controller prompts |
| Docks to combat | Chase and salvo clips, separate station and flight stills | One uninterrupted trip, matched views, geometry, surfaces, light response and motion |
| Sectors, stations and arenas | M1, M2–M5, first Vashar wave, five Roll Call sites | Multiple angles and play distances across the full route and all arenas |
| Ships and enemies | Mount and model inventory, twelve chase clips, combat samples | Multiple angles including underside, play distance, encounter and boss cues |
| Weapons, engines, shields, damage and destruction | Volley, side, close breach, debris and ordinary flight samples | Continuous HUD-on motion, separation, timing, attachment, contrast and occlusion |
| Performance | RX 590, 1920 × 1080 at 70% screen percentage, one rendered client, 60 FPS cap, headless wingman plus eight wire pilots for ten | Repeat two and ten, record percentiles, stalls and server tick overruns |
| Acceptance | Focused independent sample review only. No continuous 1× interval viewed | Fresh blind impression, prompted comparison, playback intervals, fixes and separate full-phase decision |

## Release boundary

Use only private desktops and isolated copies with artificial pilots.
Production credentials, live profile ownership, live backups, host cutover,
signing, distribution and deployment remain separate operator work. No
live installation or player data is required for this record. Keep captures,
test logs and build archives outside Git. Keep reproducible procedures here.
