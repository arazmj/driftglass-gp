"""Build or verify the standalone Intel Mac edition with Xcode, without Unreal."""

import argparse
import os
import plistlib
import re
import shutil
import subprocess
import sys
import tempfile
from dataclasses import dataclass
from pathlib import Path
from zipfile import BadZipFile, ZipFile

from assets import ROOT, SONGS, SURFACES, textures
from build import MODELS, OUT, SIM, archive_game, check_local_paths, check_payload, checksum, require_file

APP = "Driftglass GP Intel"
NAME = "DriftglassGPIntel"
IDENTIFIER = "io.github.arazmj.driftglassgp.intel"
ARCHIVE = "DriftglassGP-Intel-Mac-x86_64.zip"
MINIMUM = "13.0"
XCRUN = ["xcrun", "--sdk", "macosx"]


@dataclass(frozen=True)
class MacGame:
    title: str = APP
    name: str = NAME
    identifier: str = IDENTIFIER
    arch: str = "x86_64"
    flags: tuple = ()
    sources: tuple = ()
    notices: tuple = (ROOT / "LICENSE", ROOT / "Intel/PLAYING.txt")
    extra: tuple = ()


def metadata(game=MacGame()):
    return {
        "CFBundlePackageType": "APPL", "CFBundleIdentifier": game.identifier, "CFBundleExecutable": game.name,
        "CFBundleName": game.title, "CFBundleDisplayName": game.title, "CFBundleIconFile": "Game.icns",
        "CFBundleVersion": "4" if game.extra else "3",
        "CFBundleShortVersionString": "2.0.0", "CFBundleInfoDictionaryVersion": "6.0",
        "LSMinimumSystemVersion": MINIMUM, "LSApplicationCategoryType": "public.app-category.racing-games",
        "NSHighResolutionCapable": True, "NSPrincipalClass": "NSApplication",
        "NSLocalNetworkUsageDescription": "Driftglass GP connects to friends on your LAN to host and join races.",
        "NSHumanReadableCopyright": "Copyright (c) 2026 Driftglass GP contributors",
    }


def icon(work, resources):
    folder = work / "Game.iconset"
    folder.mkdir()
    source = work / "icon.png"
    subprocess.run(["sips", "-s", "format", "png", "Art/icon.svg", "--out", source],
                   check=True, stdout=subprocess.DEVNULL)
    for n in (16, 32, 128, 256, 512):
        for scale in (1, 2):
            filename = f"icon_{n}x{n}" + ("@2x" if scale == 2 else "") + ".png"
            subprocess.run(["sips", "-Z", str(n*scale), source, "--out", folder / filename],
                           check=True, stdout=subprocess.DEVNULL)
    subprocess.run(["iconutil", "-c", "icns", folder, "-o", resources / "Game.icns"], check=True)
    subprocess.run(["sips", "-s", "format", "png", "Art/wordmark.svg", "--out", resources / "Wordmark.png"],
                   check=True, stdout=subprocess.DEVNULL)


def build(work, folder, game=MacGame()):
    encoder = os.environ.get("FFMPEG") or shutil.which("ffmpeg")
    if not encoder:
        raise RuntimeError("Install ffmpeg or set FFMPEG to the build-time audio converter.")
    app = folder / f"{game.title}.app"
    contents = app / "Contents"
    resources = contents / "Resources"
    binary = contents / "MacOS" / game.name
    binary.parent.mkdir(parents=True)
    (resources / "Music").mkdir(parents=True)
    (resources / "Models").mkdir()
    (contents / "Info.plist").write_bytes(plistlib.dumps(metadata(game)))
    for name in MODELS:
        shutil.copyfile(f"Content/Models/{name}.obj", resources / f"Models/{name}.obj")
    textures(resources)
    for source in game.notices:
        shutil.copyfile(source, folder / source.name)
        shutil.copyfile(source, resources / source.name)
    for source, relative in game.extra:
        target = resources / relative
        target.parent.mkdir(exist_ok=True, parents=True)
        shutil.copyfile(source, target)
    icon(work, resources)
    for i, (song, _, _) in enumerate(SONGS):
        subprocess.run([encoder, "-nostdin", "-v", "error", "-i", f"Art/Music/{song}.ogg",
                        "-vn", "-map_metadata", "-1", "-c:a", "aac", "-ar", "48000", "-ac", "2",
                        "-b:a", "176k", "-movflags", "+faststart", resources / f"Music/{i}.m4a"], check=True)

    target = f"-mmacosx-version-min={MINIMUM}"
    air = work / "Track.air"
    subprocess.run([*XCRUN, "metal", "-std=macos-metal2.3", target, "-Wall", "-Werror", *game.flags,
                    "-c", "Intel/Track.metal", "-o", air], check=True)
    subprocess.run([*XCRUN, "metallib", air, "-o", resources / "default.metallib"], check=True)
    frameworks = ["AppKit", "Metal", "MetalKit", "QuartzCore", "CoreText", "CoreGraphics",
                  "ImageIO", "GameController", "AVFoundation", "Foundation"]
    subprocess.run([*XCRUN, "clang++", "-arch", game.arch, target, "-std=c++20", "-fobjc-arc", "-O2",
                    "-Wall", "-Wextra", "-Werror", "-fvisibility=hidden", "-Wl,-dead_strip",
                    f"-ffile-prefix-map={ROOT}=DriftglassGP", "-I", SIM, "-I", "Desktop",
                    *sorted(SIM.glob("*.cpp")), *sorted(Path("Desktop").glob("*.cpp")),
                    *sorted(Path("Intel").glob("*.mm")), *game.flags, *game.sources,
                    *[v for lib in frameworks for v in ("-framework", lib)],
                    "-o", binary], check=True)
    subprocess.run([*XCRUN, "strip", "-S", "-x", binary], check=True)
    binary.chmod(0o755)
    subprocess.run(["codesign", "--force", "--sign", "-", app], check=True)


def validate(folder, game=MacGame()):
    check_payload(folder)
    check_local_paths(folder)
    app = folder / f"{game.title}.app"
    contents = app / "Contents"
    resources = contents / "Resources"
    exe = contents / "MacOS" / game.name
    require_file(exe, executable=True)
    if plistlib.loads((contents / "Info.plist").read_bytes()) != metadata(game):
        raise RuntimeError("Malformed application metadata")
    for source in game.notices:
        for base in (folder, resources):
            if (base / source.name).read_bytes() != source.read_bytes():
                raise RuntimeError(f"Incorrect {source.name} in game archive")
    for source, relative in game.extra:
        if (resources / relative).read_bytes() != source.read_bytes():
            raise RuntimeError(f"Incorrect {relative} in game archive")
    data = ["Game.icns", "Wordmark.png", "default.metallib", *(p.name for p in game.notices),
            *(relative for _, relative in game.extra),
            *(f"Music/{i}.m4a" for i in range(len(SONGS))), *(f"Models/{n}.obj" for n in MODELS),
            *(f"{n}.png" for n in SURFACES)]
    for item in data:
        require_file(resources / item)
    allowed = {*(folder / p.name for p in game.notices), contents / "Info.plist", exe,
               contents / "_CodeSignature/CodeResources", *(resources / item for item in data)}
    if any(p.is_symlink() or (p.is_file() and p not in allowed) for p in folder.rglob("*")):
        raise RuntimeError("Unexpected Mac package contents")
    check_executable(exe, game.arch)
    subprocess.run(["codesign", "--verify", "--deep", "--strict", app], check=True)
    return exe


def check_executable(exe, arch="x86_64"):
    if subprocess.check_output([*XCRUN, "lipo", "-archs", exe], text=True).split() != [arch]:
        raise RuntimeError(f"The game must be a thin {arch} executable")
    version = subprocess.check_output([*XCRUN, "vtool", "-show-build", exe], text=True)
    if not re.search(rf"\bminos\s+{re.escape(MINIMUM)}(?:\.0)?\s", version):
        raise RuntimeError("Unexpected Mac deployment target")
    dependencies = subprocess.check_output([*XCRUN, "otool", "-L", exe], text=True).splitlines()[1:]
    if not dependencies or not all(s.strip().startswith(("/System/Library/", "/usr/lib/")) for s in dependencies):
        raise RuntimeError("Non-system library dependency in Mac game")


def check_zip(archive, name=ARCHIVE):
    require_file(archive)
    sidecar = archive.with_name(name + ".sha256")
    if archive.name != name or sidecar.read_text("ascii") != f"{checksum(archive)}  {name}\n":
        raise RuntimeError("Mac archive name or SHA-256 mismatch")
    with ZipFile(archive) as zipped:
        for item in zipped.infolist():
            path = Path(item.filename)
            if path.is_absolute() or ".." in path.parts or (item.external_attr >> 16) & 0o170000 == 0o120000:
                raise RuntimeError("Non-portable path in Mac ZIP")
        if zipped.testzip():
            raise RuntimeError("Damaged Mac ZIP")


def check_game(exe, mode, directory, arch="x86_64", *, world=False):
    edition = "INTEL" if arch == "x86_64" else "ARM64"
    task = subprocess.run(["/usr/bin/arch", "-" + arch, exe, f"--{mode}-check", directory],
                          check=True, text=True, stdout=subprocess.PIPE, timeout=420)
    if f"DGP {edition} {mode.upper()} CHECK PASSED" not in task.stdout:
        raise RuntimeError(f"No {edition} {mode} completion marker")
    if world and "WORLD DRIVE CPU PASSED" not in task.stdout:
        raise RuntimeError("Missing World Drive map and long route check")
    if mode == "metal" and not re.search(rf"DGP {edition} METAL LAP PASSED: [1-9]\d*\.\d{{3}} s, [1-9]\d+ offscreen frames",
                                         task.stdout):
        raise RuntimeError("Metal race did not finish")
    print(task.stdout, end="")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--verify", type=Path, help="Verify a trusted Intel ZIP and its sidecar instead of building")
    parser.add_argument("--metal-check", type=Path, help="Also run an offscreen GPU lap; save captures to a new directory")
    args = parser.parse_args()
    if sys.platform != "darwin":
        raise RuntimeError("This target requires macOS and Xcode.")
    archive = args.verify.resolve() if args.verify else None
    frames = args.metal_check.resolve() if args.metal_check else None
    if frames and frames.exists():
        raise RuntimeError("Use an unused capture directory")
    os.chdir(ROOT)
    OUT.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir=OUT) as work:
        tmp = Path(work)
        extracted = tmp / "Extracted"
        if archive:
            check_zip(archive)
            subprocess.run(["ditto", "-x", "-k", archive, extracted], check=True)
        else:
            folder = tmp / "Package"
            build(tmp, folder)
            validate(folder)
            archive = tmp / ARCHIVE
            archive_game("Mac", folder, archive, extracted)
            sidecar = tmp / (ARCHIVE + ".sha256")
            sidecar.write_text(f"{checksum(archive)}  {ARCHIVE}\n", encoding="ascii")
            check_zip(archive)
        exe = validate(extracted)
        check_game(exe, "cpu", tmp / "Profile")
        if frames:
            check_game(exe, "metal", frames)
        print(f"{checksum(archive)}  {ARCHIVE}")
        if not args.verify:
            archive.replace(OUT / ARCHIVE)
            sidecar.replace(OUT / sidecar.name)


if __name__ == "__main__":
    try:
        main()
    except (RuntimeError, OSError, subprocess.SubprocessError, BadZipFile, plistlib.InvalidFileException) as error:
        sys.exit(f"Intel build stopped: {error}")
