"""Build and smoke-test one native Driftglass GP desktop package on its target OS."""

import hashlib
import os
import plistlib
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path
from zipfile import ZipFile

ROOT = Path(__file__).resolve().parents[1]
TOOLS = ROOT / ".tools"
OUT = ROOT / ".build"
MAC = sys.platform == "darwin"
TITLE = "Driftglass GP"
VERSION = "1.0.0"
GODOT = "4.5.1"
RELEASE = f"https://github.com/godotengine/godot/releases/download/{GODOT}-stable/Godot_v{GODOT}-stable_"
SOURCE = f"https://raw.githubusercontent.com/godotengine/godot/{GODOT}-stable/"


def sha256(path):
    digest = hashlib.sha256()
    with path.open("rb") as f:
        for block in iter(lambda: f.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def fetch(name, url, checksum):
    path = TOOLS / name
    if not path.exists():
        print(f"Downloading {name}", flush=True)
        subprocess.run(
            ["curl", "-fsSL", "--retry", "3", "--proto", "=https", "-o", path, url],
            check=True,
        )
    if sha256(path) != checksum:
        raise RuntimeError(f"Checksum mismatch: remove {path} and retry")
    return path


def install():
    (TOOLS / "_sc_").touch()
    if MAC:
        editor = fetch("godot.zip", RELEASE + "macos.universal.zip",
                       "65c27959d02aaacfc131ec7ecb90179ba8045200cb02982bf2be96d117010b8a")
        binary = TOOLS / "Godot.app/Contents/MacOS/Godot"
        if not binary.exists():
            subprocess.run(["ditto", "-x", "-k", editor, TOOLS], check=True)
        subprocess.run(["codesign", "--verify", "--deep", "--strict", TOOLS / "Godot.app"], check=True)
        members = ["macos.zip"]
    else:
        editor = fetch("win-editor.zip", RELEASE + "win64.exe.zip",
                       "defccc78669e644861b4247626b01ae362cd9f23975edf19c8bfd2eb1f6a1783")
        binary = TOOLS / f"Godot_v{GODOT}-stable_win64.exe"
        with ZipFile(editor) as archive:
            archive.extract(binary.name, TOOLS)
        members = ["windows_release_x86_64.exe", "windows_release_x86_64_console.exe"]

    templates = fetch("templates.tpz", RELEASE + "export_templates.tpz",
                      "1998af37f1387684e2c211cdb483daf492fc64dc6b12096bddcdca25b6910c86")
    folder = TOOLS / "editor_data/export_templates" / f"{GODOT}.stable"
    folder.mkdir(parents=True, exist_ok=True)
    with ZipFile(templates) as archive:
        for name in members + ["version.txt"]:
            with archive.open("templates/" + name) as source, (folder / name).open("wb") as target:
                shutil.copyfileobj(source, target)
    return binary


def run(binary, label, args, marker=None):
    print(label, flush=True)
    log = OUT / (label + ".log")
    log.unlink(missing_ok=True)
    process = subprocess.run(
        [binary, "--headless", "--log-file", log.as_posix(), *args],
        cwd=ROOT, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=180,
    )
    text = process.stdout.decode(errors="replace")
    if log.exists():
        text += "\n" + log.read_text(encoding="utf8", errors="replace")
    if process.returncode or "ERROR:" in text or (marker and marker not in text):
        raise RuntimeError(f"{label} failed ({process.returncode}):\n{text[-5000:]}")
    if marker:
        print(next(line for line in text.splitlines() if marker in line))


def verify_mac(app):
    with (app / "Contents/Info.plist").open("rb") as file:
        info = plistlib.load(file)
    if (info["CFBundleShortVersionString"] != VERSION
            or info["LSApplicationCategoryType"] != "public.app-category.racing-games"
            or not info.get("NSLocalNetworkUsageDescription")):
        raise RuntimeError("Missing macOS version, category or network permission message")
    binary = app / "Contents/MacOS" / info["CFBundleExecutable"]
    archs = subprocess.check_output(["lipo", "-archs", binary], text=True).split()
    if not {"x86_64", "arm64"}.issubset(archs):
        raise RuntimeError(f"Not a universal macOS executable: {archs}")
    subprocess.run(["codesign", "--verify", "--deep", "--strict", "--verbose=2", app], check=True)
    return binary


def verify_windows(binary):
    with binary.open("rb") as file:
        file.seek(60)
        file.seek(struct.unpack("<I", file.read(4))[0])
        if file.read(6) != b"PE\0\0\x64\x86":
            raise RuntimeError("Not an x64 Windows executable")
    if not binary.with_suffix(".pck").is_file():
        raise RuntimeError("Missing Windows game data")
    return binary


def package(editor, stage):
    preset = "macOS" if MAC else "Windows Desktop"
    target = stage / (TITLE + (".app" if MAC else ".exe"))
    run(editor, "export", ["--path", "game", "--export-release", preset, target.as_posix()])
    binary = verify_mac(target) if MAC else verify_windows(target)
    run(binary, "native-smoke", ["--fixed-fps", "60", "--quit-after", "7200", "--", "--smoke"],
        "DRIFTGLASS SMOKE PASSED: " + VERSION)

    license_text = fetch("engine-license.txt", SOURCE + "LICENSE.txt",
                         "b0435e3b3e4e55238f05f4b306f30524a1b2e20147810d436eaa554fa6855c80")
    notices = fetch("engine-third-party.txt", SOURCE + "COPYRIGHT.txt",
                    "2039020f520ebd55592070ede2ef38dfbc28a6550140008da004143872789e5d")
    shutil.copyfile(license_text, stage / "GODOT-LICENSE.txt")
    shutil.copyfile(notices, stage / "GODOT-COPYRIGHT.txt")
    shutil.copyfile(ROOT / "LICENSE", stage / "LICENSE.txt")
    shutil.copyfile(ROOT / "PLAYING.txt", stage / "PLAYING.txt")
    platform = "macOS-universal" if MAC else "Windows-x64"
    name = OUT / f"Driftglass-GP-{VERSION}-{platform}"
    path = Path(shutil.make_archive(str(name), "zip", stage))
    with ZipFile(path) as archive:
        failed = archive.testzip()
        if failed:
            raise RuntimeError("Archive verification failed: " + failed)
        entry = archive.getinfo(binary.relative_to(stage).as_posix())
        if MAC and not (entry.external_attr >> 16) & 0o111:
            raise RuntimeError("The archived macOS binary is not executable")
    print(sha256(path), path.name)


def main():
    if sys.platform not in ("darwin", "win32"):
        sys.exit("Run on macOS or Windows to build for that platform.")
    OUT.mkdir(exist_ok=True)
    home = TOOLS / "home"
    home.mkdir(parents=True, exist_ok=True)
    os.environ["HOME" if MAC else "APPDATA"] = str(home)
    editor = install()
    run(editor, "import", ["--path", "game", "--import"])
    for test, marker in [("race_test", "RACE TESTS PASSED"), ("playtest", "PLAYTEST PASSED")]:
        run(editor, test, ["--path", "game", "--fixed-fps", "60", "--quit-after", "13500",
                           "--script", f"../tests/{test}.gd"], marker)
    with tempfile.TemporaryDirectory(dir=OUT) as staging:
        package(editor, Path(staging))


if __name__ == "__main__":
    main()
