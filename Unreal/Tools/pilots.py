"""Issue private-group Windows pilot files on the stopped Linux flight server."""

import argparse
import fcntl
import hashlib
import json
import os
from pathlib import Path
import re
import secrets
import stat


HEADER = "DorbitPilots1\n"
LIMIT = 1024 * 1024


def read_registry(path: Path) -> dict[str, str]:
    info = path.lstat()
    if not stat.S_ISREG(info.st_mode) or info.st_mode & 0o077 or info.st_size > LIMIT:
        raise ValueError
    data = path.read_bytes().decode("ascii")
    if not data.startswith(HEADER) or not data.endswith("\nend\n"):
        raise ValueError
    rows = data[len(HEADER):-4].splitlines(keepends=True)
    records = {}
    seen = set()
    for row in rows:
        match = re.fullmatch(r"([a-z0-9_-]{1,32}) ([0-9a-f]{64})\n", row)
        if not match:
            raise ValueError
        pilot, verifier = match.groups()
        if pilot in records or verifier in seen:
            raise ValueError
        records[pilot] = verifier
        seen.add(verifier)
    if not records:
        raise ValueError
    return records


def write_new(path: Path, text: str) -> None:
    with path.open("x", encoding="ascii") as output:
        output.write(text)
        output.flush()
        os.fsync(output.fileno())


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path, help="Dedicated --pilots directory")
    parser.add_argument("pilot", help="Stable pilot ID, 1-32 lowercase letters, digits, _ or -")
    parser.add_argument("credential", type=Path, help="New personal JSON file outside the server directory")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--init", action="store_true", help="Create a registry in an empty directory")
    mode.add_argument("--rotate", action="store_true", help="Replace a pilot token and retain the profile")
    args = parser.parse_args()
    if not re.fullmatch(r"[a-z0-9_-]{1,32}", args.pilot):
        parser.error("Invalid pilot ID")
    os.umask(0o077)
    root = args.directory
    path = root / "pilots.access"
    temporary = root / "pilots.access.tmp"
    marker = root / "pilots.access.issued"
    if args.credential.resolve().is_relative_to(root.resolve()):
        parser.error("Store the credential outside the server directory")
    if args.init:
        root.mkdir(parents=True, exist_ok=True, mode=0o700)
    directory = os.open(root, os.O_RDONLY | os.O_DIRECTORY)
    try:
        # Share the authority's single-writer lock. Never edit a live registry.
        fcntl.flock(directory, fcntl.LOCK_EX | fcntl.LOCK_NB)
        if os.path.lexists(temporary):
            parser.error("Preserve and recover interrupted pilots.access.tmp first")
        if args.init:
            if any(root.iterdir()):
                parser.error("--init requires an empty directory")
            records = {}
        else:
            if not stat.S_ISREG(marker.lstat().st_mode):
                raise ValueError
            records = read_registry(path)
        if (args.pilot in records) != args.rotate:
            parser.error("Use --rotate only for an existing pilot")
        token = secrets.token_hex(32)
        records[args.pilot] = hashlib.sha256(token.encode("ascii")).hexdigest()
        data = HEADER + "".join(f"{pilot} {value}\n" for pilot, value in records.items()) + "end\n"
        if len(data) > LIMIT:
            parser.error("Registry size limit exceeded")
        # Persist delivery before activation. Never replace a player's file.
        write_new(args.credential, json.dumps({"id": args.pilot, "token": token}, indent=2) + "\n")
        parent = os.open(args.credential.parent, os.O_RDONLY | os.O_DIRECTORY)
        try:
            os.fsync(parent)
        finally:
            os.close(parent)
        write_new(temporary, data)
        if args.init:
            # Keep private mode locked out even if the registry is later lost.
            write_new(marker, "")
        os.replace(temporary, path)
        os.fsync(directory)
    finally:
        os.close(directory)
    print("Pilot file issued. Deliver it privately.")


if __name__ == "__main__":
    try:
        main()
    except BlockingIOError:
        raise SystemExit("Stop the server and other provisioning tools first.") from None
    except (OSError, ValueError):
        raise SystemExit("Check the registry, directory permissions and unused credential path.") from None
