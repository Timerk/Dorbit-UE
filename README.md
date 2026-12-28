# Dorbit-UE

Unreal Engine 5.9. Keep the game reproducible from a small source checkout and the
specific Unreal packages it uses. This repository is public. Only publish content
you have permission to redistribute in source form.

## Map One prototype

The [flight guide](Unreal/README.md) covers controls, standalone Windows
packaging, the dedicated Linux server and multiplayer tests. The
[migration plan](Unreal/MIGRATION.md) tracks work beyond the prototype.

After [checkout setup](#set-up-a-checkout), install the
[build prerequisites](Unreal/README.md#first-setup) and run from this directory.

```powershell
py -3.12 Unreal/trial.py prepare
py -3.12 Unreal/trial.py check
py -3.12 Unreal/trial.py play
```

The first preparation uses headless Godot 4.7.2 to recreate Map One from
selected files at a pinned Dorbit revision. The exported scene is cached
locally. No previous checkout is required. The packaged client and Linux
server run independently of Godot. For a server-only build on Linux, run
`python3 Unreal/trial.py server` with a C++17 compiler and OpenSSL development
files. See [operator-issued pilots](Unreal/README.md#operator-issued-pilots)
for private group access. Use matching v29 client and server builds.
The [upgrade and rollback guide](Unreal/README.md#rehearse-a-release-and-rollback)
covers profile backups and checking engineered gear after a trade.
Use [synthetic copies](Unreal/SAVE_REHEARSAL.md) to rehearse Godot imports
into separate v20 test stores.

## Set up a checkout

Use a full clone with current Git, Git LFS and Python 3.10 or later. Run this
from the repository root in PowerShell. The local hook checks the index before
each commit and leaves Git LFS's upload hook in place.

```powershell
git lfs install --local
git lfs pull
$hook = git rev-parse --git-path hooks/pre-commit
if (!(Test-Path -LiteralPath $hook)) { Copy-Item tools/pre-commit $hook }
```

If you already have a pre-commit hook, add the checker to it. On Linux use
`install -m 755 tools/pre-commit "$(git rev-parse --git-path hooks/pre-commit)"`
for a new hook and `python3` in place of `py -3` below.

## What belongs here

- Commit UTF-8 code, scripts, project and plugin descriptors, default configuration,
  shaders and required build inputs. Keep authored files under `Build/`.
- Commit only settled, necessary `.uasset`, `.umap`, `.ubulk` and `.upayload`
  files under the project's or plugin's `Content/`. Git LFS handles these
  automatically. Check `git lfs status` before pushing. Avoid unrelated resaves.
- Keep source models, interchange files, layered textures, original audio,
  concept art, review renders and captures in a backed-up external archive.
  Record an archive ID or reproducible import instructions alongside the code.
  Share builds and review galleries outside Git.
- Regenerate caches, cooked files, local experiments, the trial importer’s
  `Content/Trial/` and `build/ue59/` locally. Keep sample packs out. Import
  only selected assets and their dependencies after checking the license.
- Keep documentation images under `docs/` as compressed PNG, JPEG or WebP.

## Budgets

| Storage | Per file | New per pull request | History |
| --- | ---: | ---: | ---: |
| Regular Git, including LFS pointers | 1 MB | 5 MB | 100 MB |
| Unreal payloads via Git LFS | 50 MB | 100 MB | 2 GB |

Documentation images have a stricter 500 KB limit each and 5 MB combined in
the current tree. Units are decimal. History measures distinct uncompressed file
versions reachable from the base, branch and index. A rename is free. Replacing a
model counts its full new size, even if a later commit deletes it.

Run before pushing, especially after updating your branch.

```powershell
git fetch origin main
git diff --cached --stat
py -3 tools/check_assets.py
py -3 -m unittest discover -s tests -v
```

The required **Asset policy** check reads Git objects and LFS pointers without
downloading game content. It checks paths in the proposed tree and sizes across
history. It cannot verify payload availability, licenses or actual use in game.
[GitHub LFS usage](https://docs.github.com/en/billing/concepts/product-billing/git-lfs)
also includes uploads outside this history, including abandoned branches.
Review account usage separately. Run the local check before uploading assets.

If a check fails, unstage the file with `git restore --staged -- <path>` and
move working files to the archive. For a missing LFS filter, install LFS and
use `git add --renormalize -- <path>`. Clean accidental versions out of your
unpublished branch before pushing. If a necessary asset cannot fit, propose a
budget change with measured costs in a separate PR before adding the asset.
