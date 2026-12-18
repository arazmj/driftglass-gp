"""Package the x64 Direct3D 11 game and exercise the extracted EXE with WARP."""

import argparse
import math
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path
from zipfile import BadZipFile, ZIP_DEFLATED, ZipFile

from assets import ROOT, SONGS, SURFACES, textures
from build import MODELS, OUT, SIM, check_binary, check_local_paths, check_payload, checksum, require_file

ARCHIVE = "DriftglassGP-Windows-x64.zip"
GAME = "DriftglassGP.exe"
FILES = {GAME, "LICENSE", "PLAYING.txt", "Data/Wordmark.png",
         *(f"Data/{name}.png" for name in SURFACES),
         *(f"Data/Models/{name}.obj" for name in MODELS),
         *(f"Data/Music/{i}.pcm" for i in range(len(SONGS)))}
SHADERS = {
    "vs_5_0": ("fullscreen", "worldVertex", "shadowVertex", "glyphVertex"),
    "ps_5_0": ("skyColor", "worldColor", "shadowLeaf", "finishColor", "glyphColor"),
}


def art(work, data):
    encoder = os.environ.get("FFMPEG") or shutil.which("ffmpeg")
    if not encoder or not shutil.which("magick"):
        raise RuntimeError("Install ImageMagick 7 and FFmpeg for build-time conversion.")
    (data / "Models").mkdir(parents=True)
    (data / "Music").mkdir()
    for name in MODELS:
        shutil.copyfile(ROOT / f"Content/Models/{name}.obj", data / f"Models/{name}.obj")
    textures(data)
    # MSVG has inconsistent gradient support. Use the flat, high-contrast
    # version of the project mark for the small Explorer and taskbar icons.
    mark = (ROOT / "Art/icon.svg").read_bytes()
    mark = mark.replace(b"url(#night)", b"#172942").replace(b"url(#signal)", b"#ddff50")
    subprocess.run(["magick", "-background", "none", "MSVG:-", "-strip", "-define",
                    "icon:auto-resize=256,128,64,48,32,16", work / "Game.ico"], check=True, input=mark)
    # Some MSVG versions apply skewX to Y, clipping the right-hand letters.
    # Apply the same shear to the raster about the SVG group's 4 px top inset.
    title = (ROOT / "Art/wordmark.svg").read_bytes().replace(b" skewX(-12)", b"")
    slope = math.tan(math.radians(-12))
    subprocess.run(["magick", "-background", "none", "MSVG:-", "-virtual-pixel", "transparent",
                    "-distort", "AffineProjection", f"1,0,{slope},1,{-4*slope},0", "-depth", "8", "-strip",
                    f"PNG32:{data / 'Wordmark.png'}"], check=True, input=title)
    for i, (song, _, _) in enumerate(SONGS):
        subprocess.run([encoder, "-nostdin", "-v", "error", "-i", ROOT / f"Art/Music/{song}.ogg",
                        "-vn", "-map_metadata", "-1", "-ac", "2", "-ar", "48000", "-f", "s16le",
                        "-c:a", "pcm_s16le", data / f"Music/{i}.pcm"], check=True)


def build(work, folder):
    for tool in ("cl", "rc", "fxc", "dumpbin"):
        if not shutil.which(tool):
            raise RuntimeError(f"Missing {tool}. Use the x64 Native Tools prompt with the Windows SDK installed.")
    for target, names in SHADERS.items():
        for entry in names:
            subprocess.run(["fxc", "/nologo", "/Ges", "/O3", "/Qstrip_debug", "/Qstrip_reflect",
                            "/T", target, "/E", entry, "/Fo", work / f"{entry}.cso", "Windows/Track.hlsl"],
                           check=True)
    art(work, folder / "Data")
    shutil.copyfile("Windows/PLAYING.txt", folder / "PLAYING.txt")
    shutil.copyfile("LICENSE", folder / "LICENSE")
    resources = work / "Game.res"
    subprocess.run(["rc", "/nologo", "/I", work, "/fo", resources, "Windows/Game.rc"], check=True)
    sources = [unit for directory in (SIM, Path("Desktop"), Path("Windows")) for unit in sorted(directory.glob("*.cpp"))]
    subprocess.run(["cl", "/nologo", "/std:c++20", "/EHsc", "/permissive-", "/utf-8", "/O2", "/MT", "/MP",
                    "/DNDEBUG", "/DUNICODE", "/D_UNICODE", "/DWIN32_LEAN_AND_MEAN", "/DNOMINMAX",
                    "/D_WIN32_WINNT=0x0A00", "/I", SIM, "/IDesktop", f"/Fo{work}{os.sep}", f"/Fe{folder / GAME}",
                    *sources, resources, "/link", "/MACHINE:X64", "/SUBSYSTEM:WINDOWS", "/INCREMENTAL:NO",
                    "/OPT:REF", "/OPT:ICF", "/MANIFEST:EMBED", "/MANIFESTINPUT:Windows/Game.manifest",
                    "d3d11.lib", "dxgi.lib", "windowscodecs.lib", "user32.lib", "gdi32.lib", "ole32.lib",
                    "shell32.lib", "uuid.lib", "iphlpapi.lib", "ws2_32.lib", "xaudio2.lib", "xinput.lib"], check=True)
    check_payload(folder)
    if {p.relative_to(folder).as_posix() for p in folder.rglob("*") if p.is_file()} != FILES:
        raise RuntimeError("Unexpected Windows staging files")


def check_imports(report):
    libraries = set(re.findall(r"(?im)^\s*([\w.-]+\.dll)\s*$", report.lower()))
    required = {"d3d11.dll", "xinput1_4.dll", "ws2_32.dll"}
    allowed = required | {"kernel32.dll", "user32.dll", "gdi32.dll", "ole32.dll", "shell32.dll", "xaudio2_9.dll",
                          "iphlpapi.dll", "advapi32.dll", "bcrypt.dll", "windowscodecs.dll", "dxgi.dll"}
    if libraries - allowed:
        raise RuntimeError(f"Non-system or unexpected Windows runtime: {sorted(libraries - allowed)}")
    if required - libraries:
        raise RuntimeError(f"Missing Windows game libraries: {sorted(required - libraries)}")
    return sorted(libraries)


def check_wordmark(path):
    width, height, coverage = subprocess.check_output(
        ["magick", path, "-alpha", "extract", "-threshold", "50%", "-format", "%w %h %[fx:mean]", "info:"],
        text=True).split()
    if (width, height) != ("1310", "128") or not 0.48 <= float(coverage) <= 0.65:
        raise RuntimeError(f"Clipped or invalid Windows wordmark ({width}x{height}, coverage {coverage})")
    print(f"Windows wordmark: {width}x{height}, alpha coverage {float(coverage):.1%}")


def extract(archive, destination):
    sidecar = archive.with_name(ARCHIVE + ".sha256")
    if archive.name != ARCHIVE or sidecar.read_text("ascii") != f"{checksum(archive)}  {ARCHIVE}\n":
        raise RuntimeError("Windows archive name or SHA-256 mismatch")
    with ZipFile(archive) as zipped:
        if (sorted(zipped.namelist()) != sorted(FILES) or
                any((item.external_attr >> 16) & 0o170000 == 0o120000 or not 0 < item.file_size < 32000000
                    for item in zipped.infolist())):
            raise RuntimeError("Unexpected Windows archive contents")
        zipped.extractall(destination)
    check_payload(destination)
    check_local_paths(destination)
    for name in FILES:
        require_file(destination / name)
    for source in (ROOT / "LICENSE", ROOT / "Windows/PLAYING.txt"):
        if (destination / source.name).read_text("utf8") != source.read_text("utf8"):
            raise RuntimeError(f"Incorrect {source.name} in Windows archive")
    data = destination / "Data"
    check_wordmark(data / "Wordmark.png")
    for name in MODELS:
        if checksum(data / f"Models/{name}.obj") != checksum(ROOT / f"Content/Models/{name}.obj"):
            raise RuntimeError(f"Incorrect model: {name}")
    for name in SURFACES:
        if checksum(data / f"{name}.png") != checksum(ROOT / f"Art/Surfaces/{name}.png"):
            raise RuntimeError(f"Incorrect surface: {name}")
    for i, (_, name, duration) in enumerate(SONGS):
        size = (data / f"Music/{i}.pcm").stat().st_size
        if size % 4 or abs(size / (48000 * 4) - duration) > 0.05:
            raise RuntimeError(f"Incorrect stereo PCM length: {name}")
    binary = destination / GAME
    check_binary(binary, "Win64")
    return binary


def check_frames(frames):
    sizes = {f"{name}.png": (1920, 1080) for name in ("Menu", "Setup", "Introduction", "Results", "Replay",
                                                      "Saffron", "Ion-Rain", "Split", "Garage", "Native", "Controls")}
    sizes.update({f"{name}.png": (1440, 810) for name in ("Grid", "Start", "Bridge", "Glasswater", "Coast")})
    sizes["Fast-Mist.png"] = (2560, 1080)
    if not frames.is_dir() or sorted(p.name for p in frames.iterdir()) != sorted(sizes):
        raise RuntimeError("Incomplete Windows preview set")
    hashes = set()
    for name, size in sizes.items():
        png = frames / name
        with png.open("rb") as image:
            if image.read(24) != b"\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR" + struct.pack(">II", *size):
                raise RuntimeError(f"Unexpected preview format: {name}")
        hashes.add(checksum(png))
    if len(hashes) != len(sizes):
        raise RuntimeError("Duplicate Direct3D frames")


def check_game(exe, directory):
    task = subprocess.run([exe, "--check", directory], cwd=directory.parent, timeout=720,
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace")
    if task.returncode:
        raise RuntimeError(f"Extracted EXE failed ({task.returncode}):\n{task.stdout}")
    lap = re.search(r"DGP WINDOWS WARP LAP PASSED: (\d+\.\d{3}) s, (\d+) offscreen frames", task.stdout)
    if not lap or float(lap[1]) <= 20 or int(lap[2]) < 60:
        raise RuntimeError("Windows WARP race lap missing or incomplete")
    markers = ["XAudio2 2.9 initialized", "Loopback via game sockets:", "LAN rematch and host disconnect passed",
               "DGP WINDOWS CPU CHECK PASSED",
               "D3D11 WARP, feature level 11.0", "DGP WINDOWS WARP CHECK PASSED", "hidden DXGI Present:",
               "DGP WINDOWS CHECK PASSED"]
    if not all(marker in task.stdout for marker in markers):
        raise RuntimeError("Incomplete Windows diagnostics")
    check_frames(directory / "Frames")
    print(task.stdout, end="")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--verify", type=Path, help="Check an existing trusted ZIP with its matching checksum")
    parser.add_argument("--frames", type=Path, help="Keep the WARP captures in a new folder")
    args = parser.parse_args()
    if sys.platform != "win32" or sys.maxsize <= 2**32:
        raise RuntimeError("Run this target with 64-bit Python on Windows.")
    archive = args.verify.resolve() if args.verify else None
    frames = args.frames.resolve() if args.frames else None
    if frames and frames.exists():
        raise RuntimeError("Use an unused frame directory")
    os.chdir(ROOT)
    OUT.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir=OUT) as work:
        tmp = Path(work)
        if not archive:
            package = tmp / "Package"
            build(tmp, package)
            archive = tmp / ARCHIVE
            with ZipFile(archive, "x", ZIP_DEFLATED) as zipped:
                for name in sorted(FILES):
                    zipped.write(package / name, name)
            sidecar = tmp / (ARCHIVE + ".sha256")
            sidecar.write_text(f"{checksum(archive)}  {ARCHIVE}\n", encoding="ascii", newline="\n")
        exe = extract(archive, tmp / "Extracted Game")
        imports = subprocess.check_output(["dumpbin", "/nologo", "/dependents", exe], text=True, errors="replace")
        print("Direct system imports:", ", ".join(check_imports(imports)))
        print("Verified PE32+ x64, system DLLs, original assets and notices. Starting the extracted game.", flush=True)
        check_game(exe, tmp / "Checks")
        if frames:
            shutil.copytree(tmp / "Checks/Frames", frames)
        print(f"{checksum(archive)}  {ARCHIVE}")
        if not args.verify:
            archive.replace(OUT / ARCHIVE)
            sidecar.replace(OUT / sidecar.name)


if __name__ == "__main__":
    try:
        main()
    except (RuntimeError, OSError, subprocess.SubprocessError, BadZipFile) as error:
        sys.exit(f"Windows build stopped: {error}")
