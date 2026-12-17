"""Validate fail-closed build guards and command construction; does not invoke UE."""

import ast
import json
import re
import sys
import tempfile
import unittest
from pathlib import Path

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root / "tools"))
import build
import assets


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
            for name in ("Tarmac.png", "Aggregate.png", "Ripples.png", "SkyKey.png", "SkyRidge.png", "SkyHarbor.png"):
                self.assertEqual((output / name).read_bytes(), (root / "Art/Surfaces" / name).read_bytes())

    def test_missing_engine_or_incompatible_version_stops(self):
        with tempfile.TemporaryDirectory() as work:
            with self.assertRaisesRegex(RuntimeError, "No Unreal installation"):
                build.checked_engine(work, "Mac")
            file = Path(work) / "Engine/Build/Build.version"
            file.parent.mkdir(parents=True)
            file.write_text('{"MajorVersion":5,"MinorVersion":7}')
            with self.assertRaisesRegex(RuntimeError, "targets Unreal Engine 5.8"):
                build.checked_engine(work, "Win64")

    def test_both_targets_cook_the_configured_map(self):
        project = json.loads(build.PROJECT.read_text())
        self.assertEqual(project["EngineAssociation"], "5.8")
        engine = (root / "Config/DefaultEngine.ini").read_text()
        game = (root / "Config/DefaultGame.ini").read_text()
        self.assertIn("GameDefaultMap=" + build.STAGE, engine)
        self.assertIn(f'MapsToCook=(FilePath="{build.STAGE}")', game)
        self.assertIn('DirectoriesToAlwaysStageAsUFS=(Path="Models")', game)
        ast.parse((root / "tools/prepare_editor.py").read_text())
        for target, arch in [("Mac", "-specifiedarchitecture=arm64+x86_64"), ("Win64", "-architecture=x64")]:
            compile_editor, prepare, cook = build.commands(["build", "editor", "uat"], target, Path("with spaces"))
            self.assertIn("DriftglassGPEditor", compile_editor)
            self.assertIn("/Engine/Maps/Entry", prepare)
            self.assertIn(arch, cook)
            self.assertIn("-platform=" + target, cook)
            self.assertIn("-map=" + build.STAGE, cook)
            self.assertIn("-archivedirectory=with spaces", cook)

    def test_no_empty_package_can_pass(self):
        with tempfile.TemporaryDirectory() as work:
            for target in ("Mac", "Win64"):
                with self.assertRaisesRegex(RuntimeError, "No cooked PAK"):
                    build.validate_game(Path(work), target)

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
