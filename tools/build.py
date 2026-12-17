"""Prepare or package Driftglass GP with the host's existing Unreal 5.8 installation."""

import argparse
import json
import os
import platform
import plistlib
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path
from zipfile import ZipFile

from assets import ROOT, OUTPUT, SONGS, SURFACES, prepare

PROJECT = ROOT / "DriftglassGP.uproject"
STAGE = "/Game/Generated/StartLine"
MODELS = ("Vela", "Kestrel", "Pulse", "Marina", "Solar", "Spire", "Grandstand")
MATERIALS = ("Solid", "Paint", "Glass", "Asphalt", "Water", "Sky", "Ghost")


def checked_engine(root, target):
    if not root:
        raise RuntimeError("Set UE_ROOT or pass --engine with an existing UE 5.8 installation.")
    engine = Path(root).resolve() / "Engine"
    version = engine / "Build/Build.version"
    if not version.is_file():
        raise RuntimeError(f"No Unreal installation at {engine.parent}: missing Engine/Build/Build.version")
    data = json.loads(version.read_text(encoding="utf-8-sig"))
    if (data.get("MajorVersion"), data.get("MinorVersion")) != (5, 8):
        raise RuntimeError("This project targets Unreal Engine 5.8, not another engine version.")
    batch = engine / "Build/BatchFiles"
    if target == "Mac":
        editor = engine / "Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor"
        build, uat = batch / "Mac/Build.sh", batch / "RunUAT.sh"
    elif target == "Win64":
        editor = engine / "Binaries/Win64/UnrealEditor-Cmd.exe"
        build, uat = batch / "Build.bat", batch / "RunUAT.bat"
    else:
        raise RuntimeError("Build on the target OS: macOS or Windows x64.")
    for path in (editor, build, uat):
        if not path.is_file():
            raise RuntimeError(f"Missing engine tool: {path}")
    return build, editor, uat


def mac_toolchain():
    major, minor = map(int, platform.mac_ver()[0].split(".")[:2])
    if not ((major == 15 and minor >= 6) or major == 26):
        raise RuntimeError("Use a compatible Mac build host (macOS 15.6 through 26.x for Xcode 26.1.1).")
    version = subprocess.check_output(["xcodebuild", "-version"], text=True)
    if not re.search(r"^Xcode 26\.[0-3](\.|$)", version, flags=re.MULTILINE):
        raise RuntimeError("Use a UE 5.8 compatible Xcode 26.0-26.3 toolchain; Xcode 26.4 is incompatible.")
    subprocess.run(["xcrun", "--sdk", "macosx", "--find", "metal"], check=True)
    subprocess.run(["xcrun", "--sdk", "macosx", "--find", "metallib"], check=True)


def windows_toolchain():
    import winreg

    program_files = Path(os.environ["ProgramFiles(x86)"])
    vswhere = program_files / "Microsoft Visual Studio/Installer/vswhere.exe"
    if not vswhere.is_file():
        raise RuntimeError("Missing Visual Studio Installer / vswhere.exe")
    install = subprocess.check_output([
        vswhere, "-latest", "-products", "*", "-version", "[17.14,19.0)",
        "-requires", "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",
        "-property", "installationPath",
    ], text=True).strip()
    if not install:
        raise RuntimeError("Visual Studio 2022 17.14+ or VS 2026 with x64 C++ tools is required.")
    with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, r"SOFTWARE\Microsoft\Windows Kits\Installed Roots",
                        0, winreg.KEY_READ | winreg.KEY_WOW64_32KEY) as key:
        kit = Path(winreg.QueryValueEx(key, "KitsRoot10")[0])
    headers = (kit / "Include").glob("10.0.*/um/Windows.h")
    if not any(int(p.parent.parent.name.split(".")[2]) >= 22621 for p in headers):
        raise RuntimeError("Windows SDK 10.0.22621.0 or newer is required.")


def commands(tools, target, dest):
    build, editor, uat = tools
    project = f"-project={PROJECT}"
    build_editor = [build, "DriftglassGPEditor", target, "Development", project, "-WaitMutex"]
    # Explicitly bootstrap on Entry, since StartLine does not exist in a clean checkout.
    content = [editor, PROJECT, "/Engine/Maps/Entry", "-unattended", "-nosplash", "-NoSound", "-NoP4",
               "-ini:Engine:[/Script/EngineSettings.GameMapsSettings]:EditorStartupMap=/Engine/Maps/Entry",
               f"-ExecutePythonScript={ROOT / 'tools/prepare_editor.py'}"]
    cook = [uat, "BuildCookRun", project, "-target=DriftglassGP", "-clientconfig=Development",
            f"-platform={target}", f"-map={STAGE}", "-build", "-cook", "-stage", "-pak", "-archive",
            f"-archivedirectory={dest}", "-unattended", "-nop4", "-utf8output"]
    cook.append("-specifiedarchitecture=arm64+x86_64" if target == "Mac" else "-architecture=x64")
    return build_editor, content, cook


def validate_content(generated, marker):
    files = ["StartLine.umap"]
    files.extend(f"{item}.uasset" for item in (*MATERIALS, *SURFACES))
    files.extend(f"{name}.uasset" for _, name, _ in SONGS)
    for file in [marker, *(generated / name for name in files)]:
        if not file.is_file() or not file.stat().st_size:
            raise RuntimeError(f"Editor preparation did not produce {file}")


def validate_game(dest, target):
    if not list(dest.rglob("*.pak")):
        raise RuntimeError("No cooked PAK in archive")
    if target == "Mac":
        bundles = list(dest.rglob("DriftglassGP.app"))
        if len(bundles) != 1:
            raise RuntimeError("Expected one Mac app in the UAT archive")
        bundle = bundles[0]
        plist = bundle / "Contents/Info.plist"
        with plist.open("rb") as source:
            data = plistlib.load(source)
        binary = bundle / "Contents/MacOS" / data["CFBundleExecutable"]
        arch = subprocess.check_output(["lipo", "-archs", binary], text=True).split()
        if set(arch) != {"arm64", "x86_64"}:
            raise RuntimeError(f"Not a universal executable: {arch}")
        if not data.get("NSLocalNetworkUsageDescription"):
            data["NSLocalNetworkUsageDescription"] = "Driftglass GP connects to friends on your LAN for private races."
            with plist.open("wb") as output:
                plistlib.dump(data, output)
        subprocess.run(["codesign", "--force", "--deep", "--sign", "-", bundle], check=True)
        subprocess.run(["codesign", "--verify", "--strict", "--deep", bundle], check=True)
    else:
        games = list(dest.glob("**/DriftglassGP/Binaries/Win64/DriftglassGP.exe"))
        if len(games) != 1:
            raise RuntimeError("Expected one Windows x64 Development executable in the UAT archive")
        binary = games[0]
        with binary.open("rb") as exe:
            exe.seek(60)
            exe.seek(struct.unpack("<I", exe.read(4))[0])
            if exe.read(6) != b"PE\0\0\x64\x86":
                raise RuntimeError("Not a Windows x64 executable")
    return binary


def package(target, dest):
    binary = validate_game(dest, target)
    log = OUTPUT / "packaged-lap.log"
    log.unlink(missing_ok=True)
    subprocess.run([binary, "-DGPTestRace", "-unattended", "-NoSound", "-nosplash", "-windowed",
                    "-ResX=1280", "-ResY=720", f"-abslog={log}"], cwd=binary.parent,
                   check=True, timeout=300)
    if not log.is_file() or "DGP PACKAGED LAP PASSED" not in log.read_text(encoding="utf8", errors="replace"):
        raise RuntimeError(f"The packaged game did not finish its test lap. Inspect {log}")
    for file in ("PLAYING.txt", "LICENSE"):
        shutil.copyfile(ROOT / file, dest / file)
    name = f"DriftglassGP-UE58-{target}-Development.zip"
    archive = dest.parent / name
    if target == "Mac":
        subprocess.run(["ditto", "-c", "-k", dest, archive], check=True)
    else:
        shutil.make_archive(str(archive.with_suffix("")), "zip", dest)
    with ZipFile(archive) as package_file:
        if package_file.testzip() or not any(p.endswith(".pak") for p in package_file.namelist()):
            raise RuntimeError("Development ZIP failed the integrity check.")
    archive.replace(ROOT / ".build" / name)
    print(f"Packaged lap passed: .build/{name}. Development build only; nothing uploaded.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--engine", default=os.environ.get("UE_ROOT"))
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--check", action="store_true", help="Check prerequisites only")
    mode.add_argument("--prepare-only", action="store_true", help="Build the editor target and create content only")
    args = parser.parse_args()
    target = {"darwin": "Mac", "win32": "Win64"}.get(sys.platform)
    tools = checked_engine(args.engine, target)
    if not shutil.which("ffmpeg"):
        raise RuntimeError("ffmpeg is required for preparing the soundtrack.")
    for name in MODELS:
        if not (ROOT / f"Content/Models/{name}.obj").is_file():
            raise RuntimeError(f"Missing {name}.obj")
    for name in SURFACES:
        if not (ROOT / f"Art/Surfaces/{name}.png").is_file():
            raise RuntimeError(f"Missing {name}.png")
    if target == "Mac":
        mac_toolchain()
    else:
        windows_toolchain()
    if args.check:
        print("Local tool checks passed. No UE compilation or packaging requested.")
        return
    prepare()
    (ROOT / ".build").mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir=ROOT / ".build") as work:
        dest = Path(work) / "Archive"
        build, content, cook = commands(tools, target, dest)
        subprocess.run(build, cwd=ROOT, check=True)
        marker = OUTPUT / "prepared.txt"
        marker.unlink(missing_ok=True)
        subprocess.run(content, cwd=ROOT, check=True)
        validate_content(ROOT / "Content/Generated", marker)
        if not args.prepare_only:
            subprocess.run(cook, cwd=ROOT, check=True)
            package(target, dest)


if __name__ == "__main__":
    try:
        main()
    except (OSError, RuntimeError, subprocess.SubprocessError) as error:
        sys.exit(f"Build stopped: {error}")
