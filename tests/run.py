"""Compile the same simulation translation units UnrealBuildTool uses, without UE."""

import os
import subprocess
import sys
from pathlib import Path


root = Path(__file__).resolve().parents[1]
core = root / "Source/DriftglassGP/Private/Sim"
out = root / ".build"
out.mkdir(exist_ok=True)
windows = sys.platform == "win32"
binary = out / ("CoreTests.exe" if windows else "CoreTests")
flags = ["-std=c++20", "-Wall", "-Wextra", "-Werror", "-Wshadow", "-fno-exceptions", "-fno-rtti"]
if "--sanitize" in sys.argv:
    flags.extend(["-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-O1", "-g"])
else:
    flags.append("-O2")
sources = sorted(core.glob("*.cpp")) + sorted((root / "tests").glob("*.cpp"))
subprocess.run([os.environ.get("CXX", "clang++"), *flags, "-I", core, *sources,
                "-o", binary, *(["-lws2_32"] if windows else [])], cwd=out, check=True)
subprocess.run([binary], cwd=out, check=True, timeout=60)
