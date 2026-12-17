"""Build the source textures and convert our original Vorbis recordings for the UE importer."""

import math
import random
import struct
import subprocess
import wave
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
OUTPUT = ROOT / "Saved/Driftglass"
SONGS = (("glasswater", "Saltlight", 120), ("saffron", "MirageRun", 320/3), ("ion", "TidalCircuit", 96))


def png(path, size, pixels):
    def chunk(kind, data):
        return (struct.pack(">I", len(data)) + kind + data
                + struct.pack(">I", zlib.crc32(kind + data)))

    rows = b"".join(b"\x00" + pixels[i:i+size*3] for i in range(0, len(pixels), size*3))
    path.write_bytes(b"\x89PNG\r\n\x1a\n"
                     + chunk(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 2, 0, 0, 0))
                     + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b""))


def textures(size=512):
    rng = random.Random(2196)
    masks, normal, waves = bytearray(), bytearray(), bytearray()
    grain = [rng.random() for _ in range(size*size)]

    def encode(x, y):
        length = math.sqrt(1 + x*x + y*y)
        return tuple(round(127.5 + 127.5*v/length) for v in (x, y, 1))

    for y in range(size):
        for x in range(size):
            i = x + y*size
            a, b = x*math.tau/size, y*math.tau/size
            n = grain[i]
            wet = (0.53 + 0.19*math.sin(3*a + math.cos(5*b)) + 0.19*math.cos(4*b + math.sin(a*3))
                   + 0.069*math.sin(a*13+b*7) + 0.062*n)
            masks.extend((round(142 + 106*n), round(181 + n*68), round(min(1, max(0.21, wet*1.42))*255)))
            normal.extend(encode((grain[y*size + (x+1) % size]-n)*0.26,
                                 (grain[(i+size) % len(grain)]-n)*0.26))
            waves.extend(encode(0.15*math.cos(6*a+5*b) + 0.09*math.sin(11*a+4*b),
                                0.32*math.sin(9*b + math.sin(5*a)) + 0.11*math.sin(22*b+13*a)))
    for name, pixels in (("Tarmac", masks), ("Aggregate", normal), ("Ripples", waves)):
        png(OUTPUT / f"{name}.png", size, pixels)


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
    textures()
    print(f"Prepared three stereo masters and three tileable texture maps in {OUTPUT}")


if __name__ == "__main__":
    prepare()
