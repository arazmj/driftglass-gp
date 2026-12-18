"""Prepare or package Driftglass GP with the host's existing Unreal 5.9.0 installation."""

import argparse
import ctypes.util
import hashlib
import json
import mmap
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

from assets import MATERIALS, ROOT, OUTPUT, SONGS, SURFACES, prepare

PROJECT = ROOT / "DriftglassGP.uproject"
OUT = ROOT / ".build"
HOSTS = {"darwin": "Mac", "linux": "Linux", "win32": "Win64"}
TARGETS = {"Mac": "macOS-arm64", "Linux": "Linux-x86_64", "Win64": "Windows-x64"}
LINUX_SDK = "v26_clang-20.1.8-rockylinux8"
STAGE = "/Game/Generated/StartLine"
MODELS = ("Vela", "Kestrel", "Pulse", "Marina", "Solar", "Spire", "Grandstand")
SIM = Path("Source/DriftglassGP/Private/Sim")


def checked_engine(root, target):
    if not root:
        raise RuntimeError("Set UE_ROOT or pass --engine with an existing UE 5.9.0 installation.")
    engine = Path(root).resolve() / "Engine"
    version = engine / "Build/Build.version"
    if not version.is_file():
        raise RuntimeError(f"No Unreal installation at {engine.parent}: missing Engine/Build/Build.version")
    data = json.loads(version.read_text(encoding="utf-8-sig"))
    if (data.get("MajorVersion"), data.get("MinorVersion"), data.get("PatchVersion")) != (5, 9, 0):
        raise RuntimeError("This project targets Unreal Engine 5.9.0, not another engine version.")
    batch = engine / "Build/BatchFiles"
    if target == "Mac":
        editor = engine / "Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor"
        build, uat = batch / "Mac/Build.sh", batch / "RunUAT.sh"
    elif target == "Linux":
        editor = engine / "Binaries/Linux/UnrealEditor"
        build, uat = batch / "Linux/Build.sh", batch / "RunUAT.sh"
    elif target == "Win64":
        editor = engine / "Binaries/Win64/UnrealEditor-Cmd.exe"
        build, uat = batch / "Build.bat", batch / "RunUAT.bat"
    else:
        raise RuntimeError("Build natively on Linux x86_64, macOS arm64 or Windows x64.")
    for path in (editor, build, uat):
        if not path.is_file():
            raise RuntimeError(f"Missing engine tool: {path}")
        if target != "Win64" and not os.access(path, os.X_OK):
            raise RuntimeError(f"Engine tool is not executable: {path}")
    return build, editor, uat


def apple_version(label, version):
    if not re.fullmatch(r"27(?:\.\d+){0,2}", version):
        raise RuntimeError(f"Expected {label} 27.x, found {version!r}.")
    parts = tuple(map(int, version.split(".")))
    if parts > (27, 9, 0):
        raise RuntimeError(f"{label} {version} exceeds the UE 5.9.0 Apple SDK limit of 27.9.0.")


def mac_toolchain():
    if platform.machine() != "arm64" or not platform.mac_ver()[0].startswith("27."):
        raise RuntimeError("Use native arm64 Python on an Apple Silicon Mac running macOS 27.x.")
    version = subprocess.check_output(["xcodebuild", "-version"], text=True).strip()
    apple_version("Xcode", version.partition("\n")[0].removeprefix("Xcode "))
    sdk = subprocess.check_output(["xcrun", "--sdk", "macosx", "--show-sdk-version"], text=True)
    apple_version("macOS SDK", sdk.strip())
    subprocess.run(["xcrun", "--sdk", "macosx", "--find", "metal"], check=True)
    subprocess.run(["xcrun", "--sdk", "macosx", "--find", "metallib"], check=True)


def linux_toolchain(root):
    if platform.machine() != "x86_64" or os.geteuid() == 0:
        raise RuntimeError("Run the Linux build as a non-root user on an x86_64 host.")
    libc, version = platform.libc_ver()
    if libc != "glibc" or tuple(map(int, version.split(".")[:2])) < (2, 28):
        raise RuntimeError("Linux requires glibc 2.28 or newer.")
    default = Path(root) / "Engine/Extras/ThirdPartyNotUE/SDKs/HostLinux/Linux_x64" / LINUX_SDK
    sdk = Path(os.environ.get("LINUX_MULTIARCH_ROOT") or default)
    compiler = sdk / "x86_64-unknown-linux-gnu/bin/clang++"
    if not compiler.is_file() or not os.access(compiler, os.X_OK):
        raise RuntimeError(f"Install the UE Linux toolchain {LINUX_SDK}; missing {compiler}")
    version = subprocess.check_output([compiler, "--version"], text=True)
    if not re.search(r"\bclang version 20\.1\.8\b", version):
        raise RuntimeError(f"UE 5.9.0 requires {LINUX_SDK}.")
    if not ctypes.util.find_library("vulkan") or not (os.getenv("DISPLAY") or os.getenv("WAYLAND_DISPLAY")):
        raise RuntimeError("The editor and game need a working desktop session and Vulkan driver.")


def windows_toolchain():
    import winreg

    if platform.machine().lower() not in ("amd64", "x86_64") or sys.maxsize <= 2**32:
        raise RuntimeError("Use a 64-bit Python interpreter on a Windows x64 machine.")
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
    arch = "arm64" if target == "Mac" else "x64"
    build_editor = [build, "DriftglassGPEditor", target, "Development", project, "-WaitMutex",
                    f"-architecture={arch}"]
    # Explicitly bootstrap on Entry, since StartLine does not exist in a clean checkout.
    content = [editor, PROJECT, "/Engine/Maps/Entry", "-unattended", "-nosplash", "-NoSound", "-NoP4",
               "-NoCrashReports", "-NoAnalytics",
               "-ini:Engine:[/Script/EngineSettings.GameMapsSettings]:EditorStartupMap=/Engine/Maps/Entry",
               f"-ExecutePythonScript={ROOT / 'tools/prepare_editor.py'}"]
    cook = [uat, "BuildCookRun", project, "-target=DriftglassGP", "-clientconfig=Development",
            f"-platform={target}", f"-specifiedarchitecture={arch}", f"-map={STAGE}",
            "-build", "-cook", "-stage", "-pak", "-iostore", "-package", "-archive", "-nodebuginfo",
            f"-archivedirectory={dest}", "-unattended", "-nop4", "-utf8output",
            "-AdditionalCookerOptions=-NoCrashReports -NoAnalytics"]
    if target == "Win64":
        cook.append("-prereqs")
    if target == "Mac":
        content.extend(["-RenderOffScreen", "-MetalOffscreenOnly"])
    return build_editor, content, cook


def validate_content(generated, marker):
    files = ["StartLine.umap"]
    files.extend(f"{item}.uasset" for item in (*MATERIALS, *SURFACES))
    files.extend(f"{name}.uasset" for _, name, _ in SONGS)
    for file in [marker, *(generated / name for name in files)]:
        if not file.is_file() or not file.stat().st_size:
            raise RuntimeError(f"Editor preparation did not produce {file}")


def check_payload(folder):
    # Keep UAT's runtime libraries, not an engine checkout, editor or build cache.
    for path in folder.rglob("*"):
        name = path.name.lower()
        if path.is_symlink():
            if path.readlink().is_absolute() or not path.resolve(strict=True).is_relative_to(folder.resolve()):
                raise RuntimeError(f"Non-portable package link: {path.relative_to(folder)}")
        if (name in {".git", ".github", "source", "intermediate", "deriveddatacache", ".env"}
                or name.startswith(("unrealeditor", "unrealbuildtool", "automationtool", "shadercompileworker"))
                or path.suffix.lower() in {".cs", ".cpp", ".h", ".pdb", ".dsym", ".pem", ".p12", ".pfx", ".key", ".log"}):
            raise RuntimeError(f"Non-runtime file in staged build: {path.relative_to(folder)}")


def require_file(path, executable=False):
    if not path.is_file() or path.stat().st_size == 0:
        raise RuntimeError(f"Missing or empty game file: {path.name}")
    if executable and not (path.stat().st_mode & 0o111):
        raise RuntimeError(f"Missing executable mode: {path.name}")


def check_cooked(game):
    paks = game / "Content/Paks"
    if not any(p.is_file() and p.stat().st_size for p in paks.glob("*.pak")):
        raise RuntimeError("No cooked PAK in the game's Content/Paks directory")
    indices = [p for p in paks.glob("*.utoc") if p.stem.lower() != "global"]
    if not indices:
        raise RuntimeError("Missing game IoStore index and data")
    for toc in indices:
        require_file(toc)
        require_file(toc.with_suffix(".ucas"))


def check_binary(binary, target):
    require_file(binary, executable=target != "Win64")
    if target == "Mac":
        if "arm64" not in subprocess.check_output(["lipo", "-archs", binary], text=True).split():
            raise RuntimeError("Missing Apple Silicon executable")
        return
    with binary.open("rb") as exe:
        header = exe.read(64)
        if target == "Linux":
            if (len(header) != 64 or header[:7] != b"\x7fELF\x02\x01\x01"
                    or struct.unpack_from("<HH", header, 16) not in ((2, 62), (3, 62))):
                raise RuntimeError("Not a Linux x86_64 ELF executable")
        elif target == "Win64":
            if len(header) != 64 or header[:2] != b"MZ":
                raise RuntimeError(f"Invalid Windows executable: {binary.name}")
            exe.seek(struct.unpack_from("<I", header, 60)[0])
            pe = exe.read(26)
            if pe[:6] != b"PE\0\0\x64\x86" or pe[24:26] != b"\x0b\x02":
                raise RuntimeError("Not a Windows x64 PE32+ executable")
        else:
            raise RuntimeError(f"Unsupported target: {target}")


def validate_mac(folder, sign):
    bundle = folder / "DriftglassGP.app"
    plist = bundle / "Contents/Info.plist"
    with plist.open("rb") as source:
        data = plistlib.load(source)
    if data.get("CFBundleExecutable") != "DriftglassGP":
        raise RuntimeError("Unexpected Mac application executable")
    binary = bundle / "Contents/MacOS/DriftglassGP"
    check_binary(binary, "Mac")
    if sign:
        # UAT's -nodebuginfo omits separate symbols, not Mach-O's local object paths.
        subprocess.run(["xcrun", "strip", "-S", binary], check=True)
        data["NSHighResolutionCapable"] = True
        if not data.get("NSLocalNetworkUsageDescription"):
            data["NSLocalNetworkUsageDescription"] = "Driftglass GP connects to friends on your LAN for private races."
        with plist.open("wb") as output:
            plistlib.dump(data, output)
        subprocess.run(["codesign", "--force", "--deep", "--sign", "-", bundle], check=True)
    if data.get("NSHighResolutionCapable") is not True:
        raise RuntimeError("Mac package does not enable high-resolution rendering")
    if not data.get("NSLocalNetworkUsageDescription"):
        raise RuntimeError("Missing Mac local network usage description")
    subprocess.run(["codesign", "--verify", "--strict", "--deep", bundle], check=True)
    return binary


def check_local_paths(folder):
    paths = {str(Path.home()), Path.home().as_posix(), str(ROOT), ROOT.as_posix(), ".copilot/session-state/"}
    needles = [path.encode(encoding) for path in paths
               for encoding in ("utf-8", "utf-16le")]
    for path in folder.rglob("*"):
        if path.is_symlink() or not path.is_file() or not path.stat().st_size:
            continue
        with path.open("rb") as file, mmap.mmap(file.fileno(), 0, access=mmap.ACCESS_READ) as content:
            if any(content.find(needle) >= 0 for needle in needles):
                raise RuntimeError(f"Local build path in packaged file: {path.relative_to(folder)}")


def validate_game(folder, target, *, sign=False):
    check_payload(folder)
    runtime = folder / "DriftglassGP.app/Contents/UE" if target == "Mac" else folder
    game = runtime / "DriftglassGP"
    check_cooked(game)
    if target == "Mac":
        return validate_mac(folder, sign)
    if target == "Linux":
        launcher = folder / "DriftglassGP.sh"
        binary = game / "Binaries/Linux/DriftglassGP"
        require_file(launcher, executable=True)
        check_binary(binary, target)
        if binary.relative_to(folder).as_posix() not in launcher.read_text(encoding="utf-8-sig"):
            raise RuntimeError("Linux launcher does not reference the staged game")
        return launcher
    if target != "Win64":
        raise RuntimeError(f"Unsupported target: {target}")
    launcher = folder / "DriftglassGP.exe"
    check_binary(launcher, target)
    check_binary(game / "Binaries/Win64/DriftglassGP.exe", target)
    return launcher


def smoke(binary, log):
    log.unlink(missing_ok=True)
    offscreen = ["-RenderOffScreen", "-MetalOffscreenOnly"] if sys.platform == "darwin" else []
    subprocess.run([binary, "-DGPTestRace", "-unattended", "-NoSound", "-nosplash", "-windowed",
                    "-NoCrashReports", "-NoAnalytics", *offscreen, f"-UserDir={log.parent / 'LapProfile'}",
                    "-ResX=1280", "-ResY=720", f"-abslog={log}"], cwd=binary.parent,
                   check=True, timeout=300)
    if not log.is_file() or not re.search(r"DGP PACKAGED LAP PASSED: [1-9]\d*\.\d{3}\b",
                                          log.read_text(encoding="utf8", errors="replace")):
        raise RuntimeError(f"The packaged game did not finish its test lap. Inspect {log}")


def archive_name(target):
    extension = "tar.gz" if target == "Linux" else "zip"
    return f"DriftglassGP-UE59-{TARGETS[target]}-Development.{extension}"


def archive_game(target, folder, archive, extracted):
    extracted.mkdir()
    if target == "Linux":
        # Keep Unix executable modes and relative library symlinks across upload.
        subprocess.run(["tar", "--numeric-owner", "--owner=0", "--group=0",
                        "-czf", archive, "-C", folder, "."], check=True)
        subprocess.run(["tar", "-xzf", archive, "-C", extracted], check=True)
    elif target == "Mac":
        subprocess.run(["ditto", "-c", "-k", "--norsrc", folder, archive], check=True)
        subprocess.run(["ditto", "-x", "-k", archive, extracted], check=True)
    else:
        shutil.make_archive(str(archive.with_suffix("")), "zip", folder)
        with ZipFile(archive) as zipped:
            zipped.extractall(extracted)


def checksum(path):
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for chunk in iter(lambda: source.read(1024*1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def package(target, dest):
    # UAT omits the extra directory if a parent already starts with its platform name.
    folder = dest / ("Windows" if target == "Win64" else target)
    if not folder.is_dir():
        folder = dest
    validate_game(folder, target, sign=True)
    for file in ("PLAYING.txt", "LICENSE"):
        shutil.copyfile(ROOT / file, folder / file)
    name = archive_name(target)
    archive = dest.parent / name
    extracted = dest.parent / "Extracted"
    archive_game(target, folder, archive, extracted)
    launcher = validate_game(extracted, target)
    for file in ("PLAYING.txt", "LICENSE"):
        if (extracted / file).read_bytes() != (ROOT / file).read_bytes():
            raise RuntimeError(f"Packaged {file} does not match the project")
    if not any(p.is_file() and p.stat().st_size for p in extracted.rglob("NOTICES.txt")):
        raise RuntimeError("Missing Unreal third-party NOTICES.txt in archive")
    if target == "Mac":
        check_local_paths(extracted)
    smoke(launcher, OUTPUT / "packaged-lap.log")
    digest = checksum(archive)
    sidecar = archive.with_name(name + ".sha256")
    sidecar.write_text(f"{digest}  {name}\n", encoding="ascii", newline="\n")
    archive.replace(OUT / name)
    sidecar.replace(OUT / sidecar.name)
    print(f"Packaged lap passed: {digest}  {name}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--engine", default=os.environ.get("UE_ROOT"))
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--check", action="store_true", help="Check prerequisites only")
    mode.add_argument("--prepare-only", action="store_true", help="Build the editor target and create content only")
    args = parser.parse_args()
    target = HOSTS.get(sys.platform)
    tools = checked_engine(args.engine, target)
    if not shutil.which("ffmpeg"):
        raise RuntimeError("ffmpeg is required for preparing the soundtrack.")
    for name in MODELS:
        if not (ROOT / f"Content/Models/{name}.obj").is_file():
            raise RuntimeError(f"Missing {name}.obj")
    for name in SURFACES:
        if not (ROOT / f"Art/Surfaces/{name}.png").is_file():
            raise RuntimeError(f"Missing {name}.png")
    for source, _, _ in SONGS:
        require_file(ROOT / f"Art/Music/{source}.ogg")
    if target == "Mac":
        mac_toolchain()
    elif target == "Linux":
        linux_toolchain(args.engine)
    else:
        windows_toolchain()
    if args.check:
        print("Local tool checks passed. No UE compilation or packaging requested.")
        return
    prepare()
    OUT.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir=OUT) as work:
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
