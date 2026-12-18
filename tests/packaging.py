"""Validate fail-closed build guards and command construction; does not invoke UE."""

import ast
import hashlib
import json
import os
import plistlib
import re
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import call, patch

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root / "tools"))
import build
import build_intel
import build_windows
import assets
import native_matrix


def check_scopes(source):
    """Catch misplaced member definitions without treating this as a UE compile."""
    text = re.sub(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'', ' ', source, flags=re.S)
    definition = re.compile(
        r'^[ \t]*(?!(?:else|return|if|for|while|switch|case)\b)(?:const\s+)?'
        r'\w+(?:::\w+)*[*&]?\s+(\w+(?:::\w+)*)\s*\([^;{}]*\)\s*(?:const\s*)?\{|[{}]', re.M)
    stack = []
    for token in definition.finditer(text):
        name = token.group(1)
        if token.group() == "}":
            if not stack:
                raise ValueError("Unmatched closing brace")
            stack.pop()
        else:
            if name and any(stack):
                raise ValueError(f"Nested function {name} at line {text.count(chr(10), 0, token.start()) + 1}")
            stack.append(name)
    if stack:
        raise ValueError("Unclosed scope")


class Packaging(unittest.TestCase):
    def test_native_units_have_sibling_functions_and_declaring_headers(self):
        private = root / "Source/DriftglassGP/Private"
        declarations = {"DriftInput": "DriftSession", "DriftLan": "DriftSession", "DriftHUD": "DriftGame"}
        for path in private.glob("*.cpp"):
            with self.subTest(unit=path.name):
                source = path.read_text()
                first = re.search(r'^#include "([^"]+)"', source, re.M)
                self.assertEqual(first[1], declarations.get(path.stem, path.stem) + ".h")
                check_scopes(source)
        with self.assertRaisesRegex(ValueError, "Nested function Nameplates"):
            check_scopes("struct Overlay {\n void Weather(double speed) {\n void Nameplates() {}\n }\n};")

    def test_surface_maps_reach_importer_unchanged(self):
        with tempfile.TemporaryDirectory() as work:
            output = Path(work)
            assets.textures(output)
            for source in (root / "Art/Surfaces").glob("*.png"):
                self.assertEqual((output / source.name).read_bytes(), source.read_bytes())

    def test_leaf_mask_cannot_be_flattened(self):
        with tempfile.TemporaryDirectory() as work, patch.object(assets, "ROOT", Path(work)):
            source = Path(work) / "Art/Surfaces"
            source.mkdir(parents=True)
            header = bytearray((root / "Art/Surfaces/Frond.png").read_bytes()[:26])
            header[25] = 2  # RGB without the alpha cutout
            (source / "Frond.png").write_bytes(header)
            with (patch.object(assets, "SURFACES", {"Frond": assets.SURFACES["Frond"]}),
                  self.assertRaisesRegex(RuntimeError, "alpha channel")):
                assets.textures(Path(work))

    def test_missing_engine_or_incompatible_version_stops(self):
        with tempfile.TemporaryDirectory() as work:
            with self.assertRaisesRegex(RuntimeError, "No Unreal installation"):
                build.checked_engine(work, "Mac")
            file = Path(work) / "Engine/Build/Build.version"
            file.parent.mkdir(parents=True)
            for minor, patch_number in ((8, 0), (9, 1), (9, None)):
                file.write_text(json.dumps(dict(MajorVersion=5, MinorVersion=minor, PatchVersion=patch_number)))
                with self.assertRaisesRegex(RuntimeError, r"targets Unreal Engine 5\.9\.0"):
                    build.checked_engine(work, "Mac")
            file.write_text('{"MajorVersion":5,"MinorVersion":9,"PatchVersion":0}')
            with self.assertRaisesRegex(RuntimeError, "Missing engine tool"):
                build.checked_engine(work, "Mac")

    def test_apple_toolchain_guard(self):
        with (patch.object(build.platform, "machine", return_value="arm64"),
              patch.object(build.platform, "mac_ver", return_value=("27.2.1", (), "arm64")),
              patch.object(build.subprocess, "check_output",
                           side_effect=["Xcode 27.2\nBuild version 18C1\n", "27.2\n"]) as query,
              patch.object(build.subprocess, "run") as tool):
            build.mac_toolchain()
            query.assert_has_calls([call(["xcodebuild", "-version"], text=True),
                                    call(["xcrun", "--sdk", "macosx", "--show-sdk-version"], text=True)])
            tool.assert_has_calls([call(["xcrun", "--sdk", "macosx", "--find", item], check=True)
                                   for item in ("metal", "metallib")])
        for supported in ("27", "27.0.0", "27.9.0"):
            build.apple_version("Xcode", supported)
        for other in ("26.4", "27.9.1", "27.10", "28.0", "27.x", ""):
            with self.subTest(version=other), self.assertRaises(RuntimeError):
                build.apple_version("macOS SDK", other)
        with patch.object(build.platform, "machine", return_value="x86_64"), self.assertRaises(RuntimeError):
            build.mac_toolchain()

    def test_all_native_targets_cook_the_configured_map(self):
        project = json.loads(build.PROJECT.read_text())
        self.assertEqual(project["EngineAssociation"], "5.9")
        self.assertEqual(set(project["TargetPlatforms"]), {"Linux", "Mac", "Windows"})
        engine = (root / "Config/DefaultEngine.ini").read_text()
        game = (root / "Config/DefaultGame.ini").read_text()
        self.assertIn("GameDefaultMap=" + build.STAGE, engine)
        self.assertIn(f'MapsToCook=(FilePath="{build.STAGE}")', game)
        self.assertIn('DirectoriesToAlwaysStageAsUFS=(Path="Models")', game)
        ast.parse((root / "tools/prepare_editor.py").read_text())
        for target, arch in [("Mac", "arm64"), ("Win64", "x64"), ("Linux", "x64")]:
            compile_editor, prepare, cook = build.commands(["build", "editor", "uat"], target, Path("with spaces"))
            self.assertIn("DriftglassGPEditor", compile_editor)
            self.assertIn("-architecture=" + arch, compile_editor)
            self.assertIn("/Engine/Maps/Entry", prepare)
            self.assertIn("-specifiedarchitecture=" + arch, cook)
            self.assertIn("-platform=" + target, cook)
            self.assertIn("-map=" + build.STAGE, cook)
            self.assertIn("-archivedirectory=with spaces", cook)
            self.assertTrue({"-build", "-cook", "-stage", "-package", "-pak", "-iostore", "-archive"} <= set(cook))
            self.assertEqual("-prereqs" in cook, target == "Win64")

    def test_no_empty_package_can_pass(self):
        with tempfile.TemporaryDirectory() as work:
            for target in ("Mac", "Win64", "Linux"):
                with self.assertRaisesRegex(RuntimeError, "No cooked PAK"):
                    build.validate_game(Path(work), target)

    def test_current_os_executable_format(self):
        target = build.HOSTS[sys.platform]
        if build.platform.machine().lower() not in ({"arm64"} if target == "Mac" else {"amd64", "x86_64"}):
            self.skipTest("Not a native packaging host")
        # A real native binary, not a game build. No Unreal installation required.
        build.check_binary(Path(sys.executable).resolve(), target)

    def test_linux_requires_engine_host_toolchain_and_display(self):
        with tempfile.TemporaryDirectory() as work:
            engine = Path(work) / "Engine"
            version = engine / "Build/Build.version"
            version.parent.mkdir(parents=True)
            version.write_text('{"MajorVersion":5,"MinorVersion":9,"PatchVersion":0}')
            tools = [engine / part for part in ("Build/BatchFiles/Linux/Build.sh", "Binaries/Linux/UnrealEditor",
                                                  "Build/BatchFiles/RunUAT.sh")]
            for path in tools:
                path.parent.mkdir(parents=True, exist_ok=True)
                path.touch(mode=0o755)
            with patch.object(build.os, "access", return_value=True):
                self.assertEqual(build.checked_engine(work, "Linux"), tuple(p.resolve() for p in tools))
            with (patch.object(build.platform, "machine", return_value="x86_64"),
                  patch.object(build.platform, "libc_ver", return_value=("glibc", "2.35")),
                  patch.object(build.os, "geteuid", return_value=1000, create=True),
                  patch.dict(os.environ, {"LINUX_MULTIARCH_ROOT": work, "DISPLAY": "", "WAYLAND_DISPLAY": ""})):
                with self.assertRaisesRegex(RuntimeError, "toolchain"):
                    build.linux_toolchain(work)
                compiler = Path(work) / "x86_64-unknown-linux-gnu/bin/clang++"
                compiler.parent.mkdir(parents=True)
                compiler.touch(mode=0o755)
                with (patch.object(build.os, "access", return_value=True),
                      patch.object(build.subprocess, "check_output", return_value="clang version 20.1.8"),
                      patch.object(build.ctypes.util, "find_library", return_value="libvulkan.so.1")):
                    with self.assertRaisesRegex(RuntimeError, "desktop"):
                        build.linux_toolchain(work)
                    os.environ["DISPLAY"] = ":1"
                    build.linux_toolchain(work)

    def test_partial_cooked_data_and_editor_files_are_rejected(self):
        with tempfile.TemporaryDirectory() as work:
            folder = Path(work)
            paks = folder / "Content/Paks"
            paks.mkdir(parents=True)
            (paks / "local.pak").write_bytes(b"index")
            (paks / "global.utoc").write_bytes(b"global")
            with self.assertRaisesRegex(RuntimeError, "IoStore"):
                build.check_cooked(folder)
            (paks / "local.utoc").write_bytes(b"index")
            with self.assertRaisesRegex(RuntimeError, "local.ucas"):
                build.check_cooked(folder)
            for name in ("Engine/Source", "Engine/Binaries/Linux/UnrealEditor", ".env", "debug.pdb"):
                path = folder / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.touch()
                with self.assertRaisesRegex(RuntimeError, "Non-runtime"):
                    build.check_payload(folder)
                path.unlink()

    @unittest.skipIf(sys.platform == "win32", "POSIX modes")
    def test_linux_permissions_and_wrong_architecture(self):
        with tempfile.TemporaryDirectory() as work, patch.object(build, "check_cooked"):
            folder = Path(work)
            launcher = folder / "DriftglassGP.sh"
            binary = folder / "DriftglassGP/Binaries/Linux/DriftglassGP"
            binary.parent.mkdir(parents=True)
            launcher.write_text(binary.relative_to(folder).as_posix())
            launcher.chmod(0o755)
            binary.write_bytes(b"\x7fELF\x02\x01\x01" + bytes(9) + b"\x03\x00\xb7\x00" + bytes(44))
            binary.chmod(0o644)
            with self.assertRaisesRegex(RuntimeError, "executable mode"):
                build.validate_game(folder, "Linux")
            binary.chmod(0o755)
            with self.assertRaisesRegex(RuntimeError, "x86_64 ELF"):
                build.validate_game(folder, "Linux")
            binary.unlink()
            binary.symlink_to(launcher)
            with self.assertRaisesRegex(RuntimeError, "Non-portable"):
                build.check_payload(folder)

    def test_wrong_windows_machine_is_rejected(self):
        with tempfile.TemporaryDirectory() as work, patch.object(build, "check_cooked"):
            folder = Path(work)
            (folder / "DriftglassGP.exe").write_bytes(b"MZ" + bytes(58) + b"\x40\0\0\0PE\0\0\x64\xaa" + bytes(20))
            with self.assertRaisesRegex(RuntimeError, "x64 PE32"):
                build.validate_game(folder, "Win64")

    @unittest.skipIf(sys.platform == "win32", "POSIX modes")
    def test_intel_only_mac_is_rejected_before_signing(self):
        with (tempfile.TemporaryDirectory() as work, patch.object(build, "check_cooked"),
              patch.object(build.subprocess, "check_output", return_value="x86_64"),
              patch.object(build.subprocess, "run") as sign):
            folder = Path(work)
            contents = folder / "DriftglassGP.app/Contents"
            (contents / "MacOS").mkdir(parents=True)
            (contents / "Info.plist").write_bytes(plistlib.dumps({"CFBundleExecutable": "DriftglassGP"}))
            binary = contents / "MacOS/DriftglassGP"
            binary.write_bytes(b"test")
            binary.chmod(0o755)
            with self.assertRaisesRegex(RuntimeError, "Apple Silicon"):
                build.validate_game(folder, "Mac", sign=True)
            sign.assert_not_called()

    def test_mac_enables_retina_even_when_lan_description_is_present(self):
        with (tempfile.TemporaryDirectory() as work, patch.object(build, "check_binary"),
              patch.object(build.subprocess, "run")):
            folder = Path(work)
            plist = folder / "DriftglassGP.app/Contents/Info.plist"
            plist.parent.mkdir(parents=True)
            settings = {"CFBundleExecutable": "DriftglassGP", "NSHighResolutionCapable": False,
                        "NSLocalNetworkUsageDescription": "Join a race."}
            plist.write_bytes(plistlib.dumps(settings))
            with self.assertRaisesRegex(RuntimeError, "high-resolution"):
                build.validate_mac(folder, sign=False)
            build.validate_mac(folder, sign=True)
            self.assertEqual(plistlib.loads(plist.read_bytes()), settings | {"NSHighResolutionCapable": True})
            build.validate_mac(folder, sign=False)

    def test_intel_edition_rejects_wrong_cpu_floor_and_external_libraries(self):
        with patch.object(build_intel.subprocess, "check_output") as inspect:
            inspect.return_value = "arm64"
            with self.assertRaisesRegex(RuntimeError, "x86_64"):
                build_intel.check_executable(Path("Game"))
            inspect.side_effect = ["x86_64", "platform MACOS\n minos 14.0\n"]
            with self.assertRaisesRegex(RuntimeError, "deployment"):
                build_intel.check_executable(Path("Game"))
            inspect.side_effect = ["x86_64", "platform MACOS\n minos 13.0\n",
                                   "Game:\n\t/usr/local/lib/optional.dylib\n"]
            with self.assertRaisesRegex(RuntimeError, "Non-system"):
                build_intel.check_executable(Path("Game"))

    def test_intel_verification_requires_a_real_metal_lap(self):
        with patch.object(build_intel.subprocess, "run") as run:
            run.return_value.stdout = "DGP INTEL METAL CHECK PASSED\n"
            with self.assertRaisesRegex(RuntimeError, "did not finish"):
                build_intel.check_game(Path("Game"), "metal", Path("Screens"))
            self.assertEqual(run.call_args.args[0][:2], ["/usr/bin/arch", "-x86_64"])

    def test_windows_edition_requires_system_libraries_and_static_runtime(self):
        imports = "  D3D11.dll\n  xaudio2_9.dll\n  XINPUT1_4.dll\n  WS2_32.dll\n  KERNEL32.dll\n  WINHTTP.dll\n  gdiplus.dll\n"
        build_windows.check_imports(imports)
        build_windows.check_imports(imports.replace("  xaudio2_9.dll\n", ""))
        for unexpected in ("MSVCP140.dll", "VCRUNTIME140_1.dll", "plugin.dll"):
            with self.assertRaisesRegex(RuntimeError, "Non-system"):
                build_windows.check_imports(imports + "  " + unexpected + "\n")
        with self.assertRaisesRegex(RuntimeError, "Missing"):
            build_windows.check_imports("  KERNEL32.dll\n")

    def test_full_size_but_clipped_windows_title_is_rejected(self):
        with patch.object(build_windows.subprocess, "check_output", return_value="1310 128 0.136916"):
            with self.assertRaisesRegex(RuntimeError, "Clipped"):
                build_windows.check_wordmark(Path("Wordmark.png"))

    def test_windows_edition_requires_the_extracted_warp_lap_and_previews(self):
        with tempfile.TemporaryDirectory() as work, patch.object(build_windows.subprocess, "run") as run:
            exe = Path(work) / "Extracted Game/DriftglassGP.exe"
            checks = Path(work) / "QA"
            run.return_value.returncode = 0
            run.return_value.stdout = "DGP WINDOWS CHECK PASSED\n"
            with self.assertRaisesRegex(RuntimeError, "lap"):
                build_windows.check_game(exe, checks)
            self.assertEqual(run.call_args.args[0], [exe, "--check", checks])
            run.return_value.stdout += "DGP WINDOWS WARP LAP PASSED: 35.171 s, 69 offscreen frames\n"
            with self.assertRaisesRegex(RuntimeError, "Incomplete Windows diagnostics"):
                build_windows.check_game(exe, checks)
            with self.assertRaisesRegex(RuntimeError, "preview"):
                build_windows.check_frames(checks)

    def test_native_archive_roundtrip_and_digest(self):
        target = build.HOSTS[sys.platform]
        with tempfile.TemporaryDirectory() as work, patch.object(native_matrix, "OUT", Path(work)):
            folder = Path(work) / "in"
            extracted = Path(work) / "out"
            folder.mkdir()
            probe = folder / "mode-probe"
            probe.write_bytes(b"archive transport test")
            probe.chmod(0o755)
            name = "probe.tar.gz" if target == "Linux" else "probe.zip"
            archive = Path(work) / name
            build.archive_game(target, folder, archive, extracted)
            restored = extracted / probe.name
            self.assertEqual(probe.read_bytes(), restored.read_bytes())
            if target != "Win64":
                self.assertTrue(restored.stat().st_mode & 0o111)
            with patch.object(native_matrix, "archive_name", return_value=name):
                digest = hashlib.sha256(archive.read_bytes()).hexdigest()
                (Path(work) / (name + ".sha256")).write_text(f"{digest}  {name}\n", encoding="ascii")
                native_matrix.verify(target)
                with archive.open("ab") as output:
                    output.write(b"corrupted")
                with self.assertRaisesRegex(RuntimeError, "checksum mismatch"):
                    native_matrix.verify(target)

    def test_a_zero_exit_cannot_reuse_a_previous_lap(self):
        with tempfile.TemporaryDirectory() as work, patch.object(build.subprocess, "run") as run:
            log = Path(work) / "probe.log"
            log.write_text("DGP PACKAGED LAP PASSED: 35.000")
            with self.assertRaisesRegex(RuntimeError, "did not finish"):
                build.smoke(Path(work) / "probe", log)
            self.assertIn("-DGPTestRace", run.call_args.args[0])
            self.assertFalse(log.exists())

    def test_private_debug_paths_block_distribution(self):
        with tempfile.TemporaryDirectory() as work:
            folder = Path(work)
            probe = folder / "symbol-probe"
            probe.write_bytes(b"\x00DriftglassGP/Source/DriftGame.cpp\x00")
            build.check_local_paths(folder)
            for encoding in ("utf-8", "utf-16le"):
                probe.write_bytes(b"\x00" + str(root / "Intermediate").encode(encoding) + b"\x00")
                with self.assertRaisesRegex(RuntimeError, "Local build path"):
                    build.check_local_paths(folder)

    def test_dispatch_requires_current_reservations_for_all_selected_platforms(self):
        sha = "c" * 40
        reservations = {"UE59_LINUX_SHA": sha, "UE59_MACOS_SHA": sha}
        with self.assertRaisesRegex(RuntimeError, "No isolated Windows"):
            native_matrix.matrix("all", sha, reservations)
        with self.assertRaisesRegex(RuntimeError, "No isolated Linux"):
            native_matrix.matrix("Linux", "a" * 40, reservations)
        with self.assertRaisesRegex(RuntimeError, "Invalid native"):
            native_matrix.matrix("other", sha, reservations)
        self.assertEqual([row["os"] for row in native_matrix.matrix("macOS", sha, reservations)["include"]], ["macOS"])
        reservations["UE59_WINDOWS_SHA"] = sha
        jobs = native_matrix.matrix("all", sha, reservations)["include"]
        self.assertEqual({job["target"] for job in jobs}, {"Linux", "Mac", "Win64"})
        self.assertEqual(len({job["archive"] for job in jobs}), 3)

    def test_editor_must_finish_and_save_map(self):
        with tempfile.TemporaryDirectory() as work:
            generated = Path(work) / "Generated"
            marker = Path(work) / "prepared.txt"
            with self.assertRaisesRegex(RuntimeError, "prepared.txt"):
                build.validate_content(generated, marker)
            marker.write_text("StartLine ready")
            with self.assertRaisesRegex(RuntimeError, "StartLine.umap"):
                build.validate_content(generated, marker)


if __name__ == "__main__":
    unittest.main()
