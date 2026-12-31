# Dorbit visual and queue handover

This is a checkpoint for a fresh machine. The visual goal is still open.
Start with the prompt below. The individual PR descriptions also contain
the test results and prompts for each branch.

## Resume the work

> Continue Timerk/Dorbit-UE from the five branches in this handover. Read
> AGENTS.md, README.md, Unreal/README.md and the visual sections of
> Unreal/MIGRATION.md and Unreal/ACCEPTANCE.md. Fetch origin, compare the
> current PR heads with this checkpoint and preserve any newer work.
> Keep changes on their respective branches. Leave merges to the maintainer.
> First verify the outstanding package and performance checks for the
> stations and lighting. Rebuild the #50 baseline on this machine. Judge the
> combined result from the normal flight camera at 1080p with HUD, including
> a continuous trip from the docks through the asteroid field into combat.
> Check the RX 590 at 70% render scale if available. Report visible defects,
> frame pacing and what you actually watched. Passing the test scripts alone
> cannot establish AAA quality. Keep the two queue PRs independent of the
> art work. Review and test staged scheduling in isolation before rollout.

| Branch | Checkpoint | PR and base |
| --- | --- | --- |
| `feat/fleet-materials` | `ec2a870` | [#50](https://github.com/Timerk/Dorbit-UE/pull/50) on main |
| `feat/flight-lighting` | `6270760` | [#54](https://github.com/Timerk/Dorbit-UE/pull/54) on #50 |
| `feat/station-environments` | `08299ef` | [#56](https://github.com/Timerk/Dorbit-UE/pull/56) on #50 |
| `feat/concurrent-trial-queue` | `8e1c427` | [#51](https://github.com/Timerk/Dorbit-UE/pull/51) on main |
| `feat/staged-trial-queue` | `2b657f7` | [#52](https://github.com/Timerk/Dorbit-UE/pull/52) on #51 |

Both stacks started from main at `095c532`. The two visual branches are
siblings. Neither contains the other. A Git merge simulation found no text
conflicts at these heads. The combination has never been validated in game.
Review the shared changes in `SectorScenery.cpp` and `import_trial.py`,
especially lamp placement on the new structures. Use a disposable integration
branch for combined testing. Keep both original PRs intact.

## Fresh Windows checkout

Use UE 5.9, Python 3.12, Git LFS, Godot 4.7.2 console and VS 2022 C++
Build Tools with the Windows and .NET Framework 4.8 SDKs. Follow the
[checkout instructions](../README.md#set-up-a-checkout) and
[first setup](README.md#first-setup). In PowerShell, for example,

```powershell
git clone https://github.com/Timerk/Dorbit-UE.git
Set-Location Dorbit-UE
git fetch origin
git switch --track origin/feat/station-environments
git lfs install --local
git lfs pull
git rev-parse HEAD
```

Choose the relevant remote branch above for each separate checkout. On
a single idle machine, run the following from the repository root.

```powershell
py -3.12 Unreal/trial.py prepare --full
py -3.12 Unreal/trial.py check
py -3.12 Unreal/trial.py check --catalog
py -3.12 Unreal/trial.py check --motion
py -3.12 Unreal/trial.py check --route-motion
py -3.12 Unreal/trial.py package
py -3.12 Unreal/trial.py check-package
```

On a shared workstation use one external launcher as described in the
queue PRs. Keep each checkout's generated content separate. The pinned
inputs are fetched by preparation. No old checkout, machine-specific
environment variables, captures or queue files are needed. Recreate
comparisons on the new hardware. Use bounded private desktop checks only.

## Lighting and stations

> Resume #54 on its existing branch. Check the committed shadow settings,
> matching sun and planet reflections, arrival hitches from sky recapture,
> pale runway sheen at grazing angles, dark structures and weak blast spill.
> Compare the final commit with #50 under the same conditions. Run
> `check-package --boss-motion`. Review the actual route and hunt footage.

The editor, catalog, motion, route, package, packaged flight and preferences
checks passed. The promising combat and boost timings in #54 precede
the last lamp and shadow configuration changes. Repeat them.

> Resume #56 on its existing branch. Finish package and packaged flight
> validation. Review all 43 generated modules at play distance, including
> the M3 dry dock, M4 relay and M5 ark. Inspect the approach and reverse
> pairs 175–184, watch the motion captures, and time combat, boost and the
> non-Nanite path. Preserve the existing collision volumes. The optional
> camera patch in the PR is for reproducing close views only.

The full import, editor, catalog, hunt and route capture checks passed.
At M3Deck the RTX 2050 measured 15.23 ms mean and 16.66 ms p95 GPU time,
up 2.07 ms in the mean over #50. The motion clips still need visual review.
Do not assume any jobs left running on the previous host finished.

## Performance and ship scale

> Rebuild #50 as the common baseline. Warm the packages, then alternate
> base, candidate, candidate, base in the same session. Use the timing
> recipe in #54. Track clocks, temperatures, GPU and frame times, p95 and
> the share over 16.67 ms. Report combat and boost separately. Include M5
> and the rifts in the catalog timing. Verify CSV coverage and exit codes.

At 1080p output and 70% render scale on the RTX 2050 laptop, two runs per
build put mean GPU time at 14.89 ms on main and 15.19 ms on #50. The share
over budget rose from 6.5% to 11.6%. On #50 combat p95 was 17.64 ms and
boost p95 was 17.28 ms. Basepass accounted for about 0.21 ms of the
increase. Check distance field updates at Channel and Wreck. The first
3,600 catalog rows missed M5 and the rifts. Flight CSVs were usable, but
the processes returned 777003 after the smoke success marker. Investigate
that exit independently. No RX 590 results are available for these branches.

> For a future ship scale pass, inspect Waymark 005–009, Ballast 020/022/023,
> Heavy 070–073 and Harbinger 165/166. Match lighting and cameras. Start
> with world-space wear width in `hull.hlsl` and contact material setup.
> Test a 2.2 cm chip cap and 3.2 cm primer cap while keeping heat stains in
> hull coordinates. Check that grey armour stays distinct at range. Inspect
> Waymark's yellow fin ends, nozzle lip, fasteners and broad weathering
> before adding geometry. Keep silhouettes, cues, exhaust anchors and
> collision unchanged. Verify readability in motion.

These are proposals. Existing wear can grow with enemy scale. The shader
allows about 6.9 cm of wear on Ballast and up to 15.8 cm on Heavy. A
Waymark fastener seat spans about 3.4 cm. After testing material changes,
consider a grab bar behind the canopy, a low starboard antenna and two ribs
per wingtip lamp using existing mesh sections. Keep the current bounds,
target fewer than 600 added triangles and check for shimmer. No ship scale
edits beyond #50 were implemented.

## Queue

> Resume #52 on top of #51. Read its installation and rollback instructions.
> Review stage transitions, cancellation, fairness and old-client behavior.
> Run the shared-lane and parallel-trial tests in temporary queues, then
> validate one prepare beside a catalog on separate prepared checkouts.
> Measure end-to-end wait and run times, memory and worker counts. Confirm
> that a build can overlap a render, two builds or two renders never
> overlap, and benchmarks and packages remain exclusive.

Only #51 was installed on the previous machine. The first six jobs after
that switch had no compatible overlap. Their mean wait was 206 seconds.
The lower wait than the previous sample cannot be credited to concurrency.
#52 needs its own external `tools/lane.py` copy and matching
`Unreal/trial.py` and `Unreal/quick_checks.py` in each participating checkout.
Install the launcher first. Never share a writable checkout or move live
tickets. Allow a full import after updating the helpers. In one synthetic
six-job run #51 took 107.7 seconds and #52 took 74.1 seconds. These were
sleeping test jobs. Real Unreal performance and peak memory remain unknown.
