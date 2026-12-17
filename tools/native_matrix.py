"""Gate native builds on an explicit per-revision reservation, never on PR data."""

import argparse
import json
import os
import re
import sys

from build import HOSTS, OUT, TARGETS, archive_name, checksum, require_file

PLATFORMS = {"Linux": "Linux", "macOS": "Mac", "Windows": "Win64"}


def matrix(platform, sha, reservations):
    if platform not in (*PLATFORMS, "all") or not re.fullmatch("[0-9a-f]{40}", sha):
        raise RuntimeError("Invalid native build request")
    jobs = []
    for os_name, target in PLATFORMS.items():
        if platform not in ("all", os_name):
            continue
        key = f"UE59_{os_name.upper()}_SHA"
        if reservations.get(key) != sha:
            raise RuntimeError(f"No isolated {os_name} runner reserved for this revision ({key}).")
        jobs.append({"os": os_name, "target": target, "name": TARGETS[target],
                     "arch": "ARM64" if target == "Mac" else "X64",
                     "python": "python" if target == "Win64" else "python3",
                     "archive": archive_name(target)})
    return {"include": jobs}


def verify(target):
    if HOSTS.get(sys.platform) != target:
        raise RuntimeError("Runner OS does not match the selected native target")
    name = archive_name(target)
    archive = OUT / name
    sidecar = OUT / (name + ".sha256")
    for path in (archive, sidecar):
        require_file(path)
        if path.is_symlink():
            raise RuntimeError(f"Expected an ordinary artifact file: {path.name}")
    if sidecar.read_text(encoding="ascii") != f"{checksum(archive)}  {name}\n":
        raise RuntimeError("Native artifact checksum mismatch")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--verify", choices=tuple(TARGETS))
    args = parser.parse_args()
    try:
        if args.verify:
            verify(args.verify)
        else:
            jobs = matrix(os.environ["PLATFORM"], os.environ["GITHUB_SHA"], os.environ)
            with open(os.environ["GITHUB_OUTPUT"], "a", encoding="utf-8") as outputs:
                print("matrix=" + json.dumps(jobs, separators=(",", ":")), file=outputs)
    except (RuntimeError, OSError) as error:
        sys.exit(str(error))
