"""Prepare the user's small Austin offline area and a local CC BY city search index."""

import argparse
import gzip
import io
import json
import re
import shutil
import tempfile
import unicodedata
import urllib.request
from pathlib import Path
from zipfile import ZipFile

from assets import ROOT

DATA = ROOT / "World/Data"
AGENT = "DriftglassGP-WorldDrive/2.0-alpha4 (Austin offline sample; github.com/arazmj/driftglass-gp)"
PLANET = "https://tiles.openfreemap.org/planet"
GAZETTEER = "https://download.geonames.org/export/dump/cities5000.zip"
TERRAIN = "https://s3.amazonaws.com/elevation-tiles-prod/terrarium/13"
TILES = [(x, y) for x in (3743, 3744) for y in (6745, 6746)]
HEIGHTS = sorted({(x // 2, y // 2) for x, y in TILES})
NOTICES = (ROOT / "LICENSE", ROOT / "World/PLAYING.txt", ROOT / "World/MAP-DATA.txt")
BUNDLED = tuple((DATA / path, "World/" + path) for path in (
    "Cities.tsv", "Austin/Source.txt", *(f"Austin/{x}-{y}.pbf" for x, y in TILES),
    *(f"Austin/dem-{x}-{y}.png" for x, y in HEIGHTS)))


def get(url, limit):
    request = urllib.request.Request(url, headers={"User-Agent": AGENT})
    with urllib.request.urlopen(request, timeout=20) as response:
        data = response.read(limit + 1)
    if not data or len(data) > limit:
        raise RuntimeError(f"Invalid download size from {url}")
    if data.startswith(b"\x1f\x8b"):
        with gzip.GzipFile(fileobj=io.BytesIO(data)) as compressed:
            data = compressed.read(limit + 1)
        if len(data) > limit:
            raise RuntimeError(f"Oversized tile from {url}")
    return data


def prepare(source, destination):
    def read(file, url, limit):
        return (source / file).read_bytes() if source else get(url, limit)

    path = destination / "Austin"
    path.mkdir(parents=True)
    template = json.loads(read("austin-planet.json", PLANET, 262144))["tiles"][0]
    if not re.fullmatch(r"https://tiles\.openfreemap\.org/planet/[\w-]+/\{z}/\{x}/\{y}\.pbf", template):
        raise RuntimeError("OpenFreeMap returned an unexpected template")
    (path / "Source.txt").write_text(template + "\n", encoding="ascii")
    for x, y in TILES:
        file = f"{x}-{y}.pbf"
        (path / file).write_bytes(read("Austin/" + file, template.format(z=14, x=x, y=y), 4000000))
    for x, y in HEIGHTS:
        file = f"dem-{x}-{y}.png"
        (path / file).write_bytes(read("Austin/" + file, f"{TERRAIN}/{x}/{y}.png", 450000))

    def aliases(name, key, columns):
        url = GAZETTEER.rsplit("/", 1)[0] + "/" + name
        rows = read(name, url, 600000).decode("utf8").splitlines()
        return {line[key]: " ".join(line[i] for i in columns)
                for line in (s.split("\t") for s in rows if s and not s.startswith("#"))}

    states = aliases("admin1CodesASCII.txt", 0, [2])
    countries = aliases("countryInfo.txt", 0, [1, 4])
    with tempfile.TemporaryDirectory(dir=destination) as temp:
        archive = Path(temp) / "cities5000.zip"
        archive.write_bytes(read(archive.name, GAZETTEER, 22000000))
        with ZipFile(archive) as cities:
            if cities.getinfo("cities5000.txt").file_size > 48000000:
                raise RuntimeError("Unexpected GeoNames archive size")
            rows = []
            for line in cities.read("cities5000.txt").decode("utf8").splitlines():
                fields = line.split("\t")
                if len(fields) != 19:
                    raise RuntimeError("Invalid GeoNames entry")
                city = fields[2].encode("ascii", errors="ignore").decode().strip()
                if not city or abs(float(fields[4])) > 85:
                    continue
                state = fields[10]
                region = (state + ", " if state and state != "00" else "") + fields[8]
                names = " ".join([states.get(fields[8] + "." + state, ""), countries.get(fields[8], ""),
                                  "UK" if fields[8] == "GB" else ""])
                terms = unicodedata.normalize("NFKD", names).encode("ascii", errors="ignore").decode().strip()
                rows.append((int(fields[14]), "\t".join([city, region, fields[4], fields[5], terms])))
    rows.sort(reverse=True)
    if len(rows) < 40000 or not any(row.startswith("Austin\tTX, US\t") for _, row in rows):
        raise RuntimeError("Incomplete city data")
    (destination / "Cities.tsv").write_text("".join(row + "\n" for _, row in rows), encoding="ascii")
    print(f"Prepared {len(rows)} offline places, {len(TILES)} street tiles and {len(HEIGHTS)} elevation tiles.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--download-austin", action="store_true", help="Explicitly fetch the Austin sample and city list")
    mode.add_argument("--from-directory", type=Path, help="Reuse an existing offline source download")
    args = parser.parse_args()
    if DATA.exists():
        parser.error("World/Data already exists. Use the bundled data to build offline.")
    with tempfile.TemporaryDirectory(dir=DATA.parent) as work:
        prepare(args.from_directory, Path(work))
        shutil.copytree(work, DATA)
