"""Submit bounded trial stages separately to an existing machine-wide FIFO launcher."""
import argparse
import os
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
TASKS = ("prepare", "build", "check", "package", "check-package", "check-pair")


def stages(tokens):
    groups = [[]]
    for token in tokens:
        if token == "--then":
            groups.append([])
        else:
            groups[-1].append(token)
    for group in groups:
        if not group or group[0] not in TASKS:
            raise ValueError("Each stage must start with one of " + ", ".join(TASKS))
        if group[0] == "prepare" and group[1:] not in ([], ["--full"]):
            raise ValueError("Use prepare or prepare --full")
    return groups


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, allow_abbrev=False)
    parser.add_argument("--lane", type=Path, default=os.environ.get("DORBIT_LANE"),
                        help="Trusted Python queue launcher shared by all agents (or DORBIT_LANE)")
    parser.add_argument("--dry-run", action="store_true", help="Print submissions without joining the queue")
    parser.add_argument("label")
    parser.add_argument("tasks", nargs=argparse.REMAINDER, help="e.g. prepare --then check --then check --menu")
    args = parser.parse_args(argv)
    if not args.lane or not args.lane.is_file():
        parser.error("Set --lane or DORBIT_LANE to the existing shared Python launcher")
    try:
        groups = stages(args.tasks)
    except ValueError as error:
        parser.error(str(error))
    for number, group in enumerate(groups, 1):
        script = "tools/scene_cache.py" if group[0] == "prepare" else "Unreal/trial.py"
        command = [sys.executable, str(args.lane.resolve()), f"{args.label}-{number}-{group[0]}",
                   "--", sys.executable, str(ROOT / script), *group]
        if args.dry_run:
            print(subprocess.list2cmdline(command))
            continue
        # The launcher releases its lock before returning. Submit no future tickets.
        result = subprocess.run(command, cwd=ROOT)
        if result.returncode:
            return result.returncode
    return 0


if __name__ == "__main__":
    sys.exit(main())
