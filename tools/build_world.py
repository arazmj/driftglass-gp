"""Package the native World Drive Metal game for Apple Silicon or Intel Mac."""

import argparse
from dataclasses import replace
import platform
import os
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path
from zipfile import BadZipFile

from build import OUT, ROOT, archive_game, checksum
from build_intel import MacGame, build, check_game, check_zip, validate
from world_data import BUNDLED, DATA, NOTICES

def edition(arch):
    base = MacGame() if arch == "x86_64" else MacGame(
        title="Driftglass GP World Drive", name="DriftglassGPWorld",
        identifier="io.github.arazmj.driftglassgp.worlddrive", arch="arm64")
    return replace(base,
        flags=("-DDGP_WORLD",),
        sources=("-I", "World", "-I", "Intel", *sorted(Path("World").glob("*.cpp")),
                 *sorted(Path("World").glob("*.mm")), "-lz"),
        notices=NOTICES, extra=BUNDLED)


def drive(exe, frames, live, arch):
    arg = "--world-live" if live else "--world-check"
    test = subprocess.run(["/usr/bin/arch", "-" + arch, exe, arg, frames],
                          text=True, timeout=360, stdout=subprocess.PIPE)
    print(test.stdout, end="")
    test.check_returncode()
    if not all(s in test.stdout for s in ("WORLD DRIVE AUSTIN FINISH", "WORLD DRIVE ALTERNATE FINISH",
                                           "WORLD DRIVE CHECK PASSED")):
        raise RuntimeError("Missing extracted route result")
    if live and "WORLD DRIVE LONDON FINISH" not in test.stdout:
        raise RuntimeError("Missing second district result")
    names = ["Home", "Austin-Plan", "Austin-Bridge", "Austin-Congress", "Austin-Capitol",
             "Austin-Finish", "Austin-Alternate", "Austin-Turn", "City-Picker", "City-Keyboard",
             "Cities", "Coordinates", "Map-Credits"]
    if live:
        names += ["London-Plan", "London-Bridge", "London-Street", "London-Finish"]
    for name in names:
        with (frames / f"{name}.png").open("rb") as png:
            if png.read(24) != b"\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR" + struct.pack(">II", 1920, 1080):
                raise RuntimeError(f"Unexpected Metal frame: {name}")
    if len({checksum(frames / f"{name}.png") for name in names}) != len(names):
        raise RuntimeError("Duplicate World Drive captures")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--arch", choices=("arm64", "x86_64"), default=platform.machine())
    parser.add_argument("--verify", type=Path, help="Run a trusted existing game ZIP with its sidecar")
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--frames", type=Path, help="New folder for offscreen Metal captures")
    mode.add_argument("--cpu-only", action="store_true", help="Run CPU, map, audio and UDP checks on GPU-less CI")
    parser.add_argument("--live", action="store_true", help="Also load a small London area (saved for reuse)")
    parser.add_argument("--extract", type=Path, help="Retain the entire extracted app and notices in a new folder")
    args = parser.parse_args()
    if sys.platform != "darwin" or args.arch not in ("arm64", "x86_64"):
        raise RuntimeError("Use macOS with Xcode's Metal tools.")
    if args.live and not args.frames:
        parser.error("--live requires --frames")
    name = f"DriftglassGP-WorldDrive-Mac-{args.arch}.zip"
    frames = args.frames.resolve() if args.frames else None
    output = args.extract.resolve() if args.extract else None
    archive = args.verify.resolve() if args.verify else None
    if (frames and frames.exists()) or (output and output.exists()):
        raise RuntimeError("Use new folders for captures and for the extracted app.")
    if not DATA.is_dir():
        raise RuntimeError("Open data missing: read World/MAP-DATA.txt before using tools/world_data.py.")
    os.chdir(ROOT)
    OUT.mkdir(exist_ok=True)
    game = edition(args.arch)
    with tempfile.TemporaryDirectory(dir=OUT) as work:
        tmp = Path(work)
        extracted = tmp / "Extracted"
        if archive:
            check_zip(archive, name)
            subprocess.run(["ditto", "-x", "-k", archive, extracted], check=True)
        else:
            folder = tmp / "Package"
            build(tmp, folder, game)
            validate(folder, game)
            archive = tmp / name
            archive_game("Mac", folder, archive, extracted)
            sidecar = tmp / (name + ".sha256")
            sidecar.write_text(f"{checksum(archive)}  {name}\n", encoding="ascii")
            check_zip(archive, name)
        exe = validate(extracted, game)
        check_game(exe, "cpu", tmp / "Profile", game.arch, world=True)
        if frames:
            check_game(exe, "metal", tmp / "Circuits", game.arch)
            drive(exe, frames, args.live, game.arch)
        if output:
            shutil.move(extracted, output)
            validate(output, game)
        print(f"{checksum(archive)}  {name}")
        if not args.verify:
            archive.replace(OUT / name)
            sidecar.replace(OUT / sidecar.name)


if __name__ == "__main__":
    try:
        main()
    except (RuntimeError, OSError, subprocess.SubprocessError, BadZipFile) as error:
        sys.exit(f"World Drive stopped: {error}")
