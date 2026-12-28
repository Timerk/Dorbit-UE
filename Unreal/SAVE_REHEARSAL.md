# Offline pilot import rehearsal

This tool converts **synthetic copies** of Godot `pilots.json` into separate
disposable UE v21 test stores. It reads no account files and makes no service
calls. It cannot authorize a login, merge stores or switch live players.

Run the complete rehearsal on Linux x86-64 with Python 3.10+ and a C++17
compiler from the repository root.

```sh
python3 -m unittest discover -s tests -p test_save_rehearsal.py -v
```

The [tests](../tests/test_save_rehearsal.py) generate all copies in temporary
directories. Linux also compiles both C++ programs, imports both kinds and
checks the 5,504-byte records through the [native reader](../tests/save_rehearsal.cpp).
This includes all twelve hunt targets, a two-pilot trade already reflected
in a checkpoint, both campaign endings, an unfinished mission, Roll Call,
gate operations, surveys, relay reconstruction, all six engineering paths,
duplicate spares, all four utilities, journal replay, a timed build,
robot expiry and delivery to an expanded parked hold.
A second server pilot has a full wallet and two pending hunts. Spending
allows one payout. Retrying the purchase and opening the profile twice
must preserve that single payout. Other platforms run the Python cases.

The format reference is Dorbit [8f50b76e](https://github.com/Timerk/Dorbit/tree/8f50b76e),
especially `scripts/pilot_store.gd`, `offline_store.gd`, `combat_journal.gd`,
`equipment.gd`, `extras.gd`, `engineering.gd`, `expedition.gd`, `expedition_sites.gd`,
`tests/extras_test.gd`, `tests/pilot_persistence_test.gd`
and `tests/combat_journal_test.gd`.
The game reads neither these ledgers nor the conversion protocol.

## Prepare and repeat

For manual tests use synthetic fixtures in a private working directory
**outside** Git, game directories and backups. Keep an untouched baseline
and make working copies from the same checkpoint. Use no live data.

* `guest-copy/pilots.json` contains the single offline guest.
* `server-copy/pilots.json` contains the whole ledger. For schema 8 include
  its matching `pilots.json.combat` even if it only contains a header.
  Preserve the original bytes. A backup snapshot alone may predate combat.
* Exclude account files. Never clear a lock, discard a temporary file or
  fabricate a journal header to get past a refusal. Schemas 1 through 7
  have no journal or kind marker. The operator supplies their kind.

Use Python 3.10+ and a C++17 compiler. From the repository root on Linux
x86-64, set `work` to the private directory that contains the two copies.

```sh
umask 077
work=/absolute/path/to/private-rehearsal
c++ -std=c++17 -O2 Unreal/Tools/save_rehearsal.cpp -o "$work/convert"
for kind in guest server; do
    python3 Unreal/Tools/save_rehearsal.py --kind "$kind" --helper "$work/convert" \
        --copy "$work/$kind-copy" --out "$work/$kind-test" || exit 1
    python3 Unreal/Tools/save_rehearsal.py --kind "$kind" --helper "$work/convert" \
        --copy "$work/$kind-copy" --out "$work/$kind-test" --verify || exit 1
done
```

Rebuild the helper and use the Python reader from the same checkout.
Both use the private `rehearsal-v21` format.
Only run it through the front end, which supplies a private staging directory.

Each run validates the entire copy. A refusal reports the first error and,
where applicable, a one-based pilot ordinal. No pilot is published until
every profile passes [StationProfile validation and ProfileFile read-back](Source/Dorbit/StationRules.h).
The output root must be new. A failed publication can leave an empty root.
Use a fresh destination after investigating the failure.

* `guest-test/guest/guest.profile` has kind Offline.
* `server-test/server/pilot-000001.profile` and subsequent files have kind
  Server, in sorted legacy ID order. Ordinals are specific to this roster.
  The filenames deliberately cannot be used as bearer keys. Test with
  `ProfileFile` by path. Keep the directory out of any running authority.
* `--verify` converts again into temporary storage and checks the exact file
  set and bytes. It never replaces a changed file or adds a missing pilot.
  Run it before advancing clocks or playing on any working copy.

## What carries over

* Schemas 1 through 8 use version-specific defaults for absent equipment,
  cargo, ammunition, boosts and industry. Pre-6 industry converts the old
  currency at 100 credits per unit and maps its robot type to Advanced.
  A pilot without a lab gets UE's unstarted Foundry, initialized on the first
  authority tick. Existing clocks remain at their saved Unix second.
* The tool preserves credits, ten ammunition balances, unspent
  points, skills, resets, campaign step and durable progress, channel choice,
  and all three Roll Call steps, endings and tracking. It maps Vashar,
  Korrath and Sylith parts, signal states and operation counters, including
  the original single Vashar layout. Absent gates start available and empty.
  Completed operations stay done without another cache or payout.
* The survey chart preserves discovered signals, archived sites, circuit
  legs and repairs. The intel count must equal the number of archived
  sites. Four-counter ledgers retain any Last Light survey bits and start
  its leg and repair counters at zero. Last Light uses the fifth ledger
  slot even though its map ID is 7. The optional five-bit memory mask uses
  the same sector order. Memories can be found before a survey. Missing
  masks start at zero and the conversion never pays these rewards again.
  A missing chart starts empty.
* A legacy `contract` or up to three `contracts` keep their targets, progress,
  required counts, credit rewards and research. A missing research reward
  uses the original offer's value. The converter pays nothing. A ready run
  stays pending until the normal authority can settle it, possibly on open.
* Godot accepts hunts outside the equipment sequence. UE assigns each run a
  local number in [offer order](Source/Dorbit/HuntBoard.h), counting down
  from the saved revision and skipping the shipment number. If there are
  too few positive numbers the revision rises just enough to fit them.
  Inventory and shipment checks use the original revision first. Repeated
  legacy run IDs anywhere in the input or mismatched target keys fail.
* Each distinct hull maps by catalog ID, including `pathfinder` to Waymark.
  Each item contributes once to total ownership, including installed gear.
  Laser and generator slots, launcher, Mender, Watchdog operation, all cargo
  and resource reserves follow their hull. UE stores extras by function.
  Traded starter gear may be absent or stored on another pilot. Only the
  resulting inventory and balances transfer. No trade executes on import.
  Timed reserves round up to the next 60 Hz tick. Shot counts stay integral.
* Stowaway (`cargo-expander`) doubles the hold before Cargo Compression.
  The converter checks the shipment against the fitted recipient, including
  parked ships. Junction (`slot-cpu-1`) must occupy a base extra slot.
  Both added slots retain their occupants, including a Mender or Watchdog,
  even if a base slot is empty. Item order in the ledger does not matter.
* Fitted Quartermaster (`ammo-cpu`) and Regulator (`generator-cpu`) keep
  their boolean `enabled` flags, which default to off. Watchdog defaults
  to on. Only Quartermaster accepts `ammo_type`, one of `x1` (default),
  `x2` or `x3`, including when disabled. Conversion never buys ammunition
  or applies boosts. Check settings before flying a disposable working
  copy, since enabled controllers can spend credits and cargo in flight.
  Each utility counts once toward the revision budget for ownership and
  once more if installed.
* Each laser, shield or engine copy may have a whole `level` from 1 to 10
  and a matching `specialization`. Omit both for factory equipment. Lasers
  accept Power or Hunter, shields Capacity or Recovery, and engines Cruise
  or Sprint, including the starter Ion. Launchers and extras cannot have
  either field. The helper uses the [game catalog](Source/Dorbit/EngineeringState.h)
  to check the path and preserves the exact slot on active and parked hulls.
  Stored copies with the same model, path and level share a count. Factory
  copies remain available separately. No materials are spent or refunded.
  The original revision must cover every level across all copies in addition
  to the usual ownership and fitting requirements.
* Stock, power flags, levels, build deadlines, allocation turn, collector
  activation times, kinds and queues, and shipment sequence, manifest,
  dispatch hull and times survive. Fractional production rounds to the
  nearest 1/36,000 unit. Last-minute display statistics are validated and
  omitted. UE settles elapsed work and delivers pending cargo on its clock.
* Schema 8 server replay checks the 1 MiB bound, journal ID, final newline,
  SHA-256 of each original body, pilot and ship IDs and contiguous sequence.
  The file must cover the checkpoint. Older entries can predate a hull
  purchase. They never overwrite the checkpoint. Later transactions replace
  whole ammunition or boost holdings in order, exactly once per conversion.
  The guest has no journal. Repeating the conversion always starts from the
  input snapshot. Publication refuses any existing destination.

## Relay world limits

The [relay network](Source/Dorbit/Expedition.h) derives facility stages from
campaign progress and jams from completed circuits and repairs. A guest
uses one profile. A server needs the entire roster, including absent pilots.
The anonymous test filenames are intentionally ignored by server startup.
The Linux test loads both converted server profiles by path and adds each
once to a fresh network. It checks that the first pilot's M1 jam clears
with the other pilot's repair and that M5 progress stays separate from
arena maps. The converter writes no shared world file. Verifying one
profile alone cannot establish the shared network state.

## What stays out

The verifier is checked for shape and discarded. No account or pilot
identity, item or hull instance IDs, extra slot order, legacy hunt IDs,
journal metadata, trade history or invitations transfer. No arena session,
live ship position, partial scan, loose loot, unsaved combat or client
preferences are reconstructed. Verification compares projected profiles.
It cannot establish ownership, detect a missing whole journal suffix after
the checkpoint or prove that two different inputs with identical projected
values were the same backup. Keep an independent baseline manifest.

The converter preserves the operator's Premium flag. An in-flight order
keeps its original timestamps after a flag change. The trip must match
either the normal or the half-duration rate for its manifest.

Unsupported progress stops the run, including joining state and invalid
engineering data. UE stores spares by count. The
converter refuses a stored Watchdog switched off, a stored spending
controller switched on or a stored Quartermaster set to `x2` or `x3`.
Duplicate hull models, missing Waymark, impossible slots, excess cargo, inconsistent
job durations, timestamps outside UE's range, insufficient revision budgets
and unknown fields also fail. Some legitimate Godot trades or bulk purchases
cannot meet the UE revision rules. Preserve those copies for
future work. Do not edit away progress to manufacture a passing import.

## Synthetic restore drill

1. Preserve the baseline and its backup manifest. Record the matching legacy
   game and server revisions. Compare the working input bytes to the baseline
   after conversion. No output belongs in the source directory.
2. Keep the verified UE results untouched. Use another disposable copy for
   clock advancement and reload tests. Check a parked shipment recipient,
   robot expiry, wallet, ammunition, story endings, fitted grades and stored
   counts by model, path and level before and after reload. Check which
   items Junction releases, the cargo limit and both controller settings.
3. Recreate both input directories from the baseline at fresh paths. Check
   their bytes against the manifest and repeat `--verify` against the original
   UE test stores. A missing or mismatched journal fails the drill.
4. For rollback, set aside the test stores and use the unchanged synthetic
   baseline. This offline test provides no live restore or authentication coverage.
