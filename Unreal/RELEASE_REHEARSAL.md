# Rehearse a release with synthetic pilots

Use the [flight guide](README.md#rehearse-a-release-and-rollback) to build
and check both releases. Record each source revision, wire version, profile
version and package digest. Use a v30, v31 or v32 server with v21 profiles as
the baseline and a v33 candidate with v22 profiles. The test defaults to v30.
For v31 or v32 set `DORBIT_TEST_PREVIOUS_PROTOCOL` to `31` or `32`.
Recover pending trades or gate awards with the matching build before upgrading.
Rollback restores the checkpoint taken before any candidate orders. Older
readers reject v22 profiles and journals. Keep all packages, logs and synthetic stores outside Git.
Use no player data, installed game or running service.

## Windows package

Prepare a private scratch directory outside the checkout with enough room
for two copies of the previous package and one of the candidate. With the
previous release in `build/ue59/standalone/Windows`, run

```powershell
py -3.12 Unreal/Tools/rehearse_package.py D:\Scratch
```

Keep the printed directory, including `before.json`. Build the candidate in
the normal output path. Use the actual directory names printed on your host
in place of the two examples below.

```powershell
py -3.12 Unreal/trial.py check-package
py -3.12 Unreal/Tools/rehearse_package.py D:\Scratch --previous D:\Scratch\DorbitRelease-example1
py -3.12 Unreal/trial.py check-package --installed D:\Scratch\DorbitRelease-example2\Windows
```

The [staging tool](Tools/rehearse_package.py) hashes every file with SHA-256.
It refuses links, Saved directories, missing required files, a changed backup
or an identical update. Every swap takes place inside a new directory. It
checks the baseline copy, update, rollback and reinstalled update, then checks
the original backup again. The two bounded private desktop checks above cover
startup and guest persistence. File comparison alone cannot establish either.

## Linux server and offline guest

Use a private Linux x86-64 host with Python 3.10+, C++17 and OpenSSL
development files. Build both releases with `python3 Unreal/trial.py server`
on Linux. The Zig private test build refuses issued pilots. Keep each
trusted binary beside its own `map1.colliders`. From the candidate checkout,
set the paths to those two builds and run

```sh
umask 077
export DORBIT_TEST_PREVIOUS_SERVER=/scratch/previous/Linux/DorbitServer
export DORBIT_TEST_PILOT_SERVER=/scratch/candidate/Linux/DorbitServer
sha256sum "$DORBIT_TEST_PREVIOUS_SERVER" "$DORBIT_TEST_PILOT_SERVER" \
    "$(dirname "$DORBIT_TEST_PREVIOUS_SERVER")/map1.colliders" \
    "$(dirname "$DORBIT_TEST_PILOT_SERVER")/map1.colliders"
python3 -m unittest discover -s tests -p test_release_restore.py -v
```

Require both tests to pass without skips. The [restore tests](../tests/test_release_restore.py)
use temporary directories. The two paths below have separate data and identities.

* **Import and restore.** Generate synthetic schema 8 guest and server
  checkpoints, including the server combat journal. Convert and verify.
  Reload two independent copies with the native profile reader. Check
  equipment, timed delivery, pending payouts and shared relay reconstruction.
  Restore the inputs at new paths, verify against the preserved output and
  repeat conversion. File contents, owner, modes and directory entries must
  match. The [offline rehearsal](SAVE_REHEARSAL.md) covers refusal cases.
* **Issued pilots.** Start the previous authority on loopback with temporary
  test credentials. Purchase a Tern I spare, add upgrade materials to that
  stopped synthetic profile and buy Hunter +1. Copy the stopped store with
  both profiles and the registry. Connect both returning pilots and a new
  pilot to a separate candidate copy. Trade the spare for 100 credits.
  Restart and reconnect. The sender must have 7,850 credits and no spare.
  The recipient must have 17,900 credits and exactly one Hunter +1 spare.
  Restart the previous build from a fresh checkpoint copy. The sender must
  again hold 7,750 credits and the spare, the recipient 18,000 credits and
  no spare. The third profile must be absent. Preserve the candidate copy and
  checkpoint unchanged for the duration of these checks.

Running the same build twice only exercises the procedure. Anonymous imports
stay outside the authority. These results cannot establish a live migration,
recovery of real accounts or compatibility with a different wire version.
