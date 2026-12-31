# Dorbit-UE workflow

- Read [the asset policy](README.md) before importing or moving content. Keep
  this public Unreal Engine 5.9 repository independent of the old game history.
  Port selected source files only. Never copy a checkout, asset library, cache
  or working art archive into Git.
- Use Git LFS for required Unreal packages under project or plugin Content/.
  Leave raw inputs and experiments in the external archive. Do not force-add
  ignored content, resave unrelated assets or bypass the budgets.
- Start a branch from current origin/main. Use matching type prefixes for
  branches and PRs, such as `feat/ship-controls` and `feat: add ship controls`.
  Open a PR against main and leave merging to the maintainer.
- Use the [flight guide](Unreal/README.md) for builds and tests. Run Windows
  game checks on a private desktop via the bounded `check`, `check-package` or
  `check-pair` tasks. Leave interactive play to the user unless requested.
- Before pushing, run the checks in the README and review `git lfs status`.
  For asset changes report the new payload size, the game reference that needs
  the asset, redistribution rights and how you tested it. If a limit blocks
  the work, explain the cost before changing the policy.
- For ships, places, effects or HUD art, follow the
  [visual direction](Unreal/VISUAL_DIRECTION.md) and the
  [visual development skill](.agents/skills/aaa-visual-development/SKILL.md).
