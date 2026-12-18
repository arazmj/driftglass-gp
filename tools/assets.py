"""Stage baked surface maps and convert our original Vorbis recordings for the UE importer."""

import shutil
import struct
import subprocess
import wave
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OUTPUT = ROOT / "Saved/Driftglass"
SONGS = (("glasswater", "Saltlight", 120), ("saffron", "MirageRun", 320/3), ("ion", "TidalCircuit", 96))
SURFACES = {
    "Tarmac": (2048, 2048), "Aggregate": (2048, 2048), "Ripples": (1024, 1024),
    "SkyKey": (4096, 2048), "SkyRidge": (4096, 2048), "SkyHarbor": (4096, 2048),
    "RoadWear": (2048, 2048), "Strata": (1024, 1024), "Frond": (1024, 512),
    "Circuit": (2048, 1024), "Glazing": (1024, 1024), "Veil": (1024, 1024), "Beads": (1024, 1024),
}
MATERIALS = ("Solid", "Paint", "Glass", "Asphalt", "Water", "Sky", "Ghost",
             "Structure", "Rock", "Canopy", "Panel", "Facade", "Particles", "Trim")


def textures(destination):
    for name, size in SURFACES.items():
        source = ROOT / f"Art/Surfaces/{name}.png"
        with source.open("rb") as png:
            header = png.read(26)
        if (not header.startswith(b"\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR")
                or header[16:24] != struct.pack(">II", *size)
                or header[25:26] not in (b"\x02", b"\x06")):
            raise RuntimeError(f"Expected a {size[0]}x{size[1]} RGB surface: {source.name}")
        if name == "Frond" and header[25] != 6:
            raise RuntimeError("Frond.png requires an alpha channel for leaf cutouts")
        shutil.copyfile(source, destination / source.name)


def prepare():
    OUTPUT.mkdir(parents=True, exist_ok=True)
    for source, name, duration in SONGS:
        audio = OUTPUT / f"{name}.wav"
        subprocess.run(["ffmpeg", "-hide_banner", "-loglevel", "error", "-nostdin", "-y",
                        "-i", ROOT / f"Art/Music/{source}.ogg", "-map_metadata", "-1",
                        "-ac", "2", "-ar", "48000", "-c:a", "pcm_s16le", audio], check=True)
        with wave.open(str(audio), "rb") as sample:
            if (sample.getnchannels() != 2 or sample.getframerate() != 48000 or sample.getsampwidth() != 2
                    or abs(sample.getnframes() / 48000 - duration) > 0.05):
                raise RuntimeError(f"Unexpected PCM format or length for {name}")
    textures(OUTPUT)
    print(f"Prepared three stereo masters and {len(SURFACES)} textures in {OUTPUT}")


if __name__ == "__main__":
    prepare()
