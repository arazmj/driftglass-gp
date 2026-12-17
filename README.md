# Driftglass GP · Unreal Engine 5.8

**Development branch, not a binary release.** This is the C++ Unreal port for macOS and Windows. It has no dependency on the previous engine. The existing [v1.0.0 downloads](https://github.com/arazmj/driftglass-gp/releases/tag/v1.0.0) are still the original game, **not** Unreal builds.

![Pulse, Vela and Kestrel in the studio](docs/Driftglass-Lineup.jpg)

*Offline Blender render of the authored car models in this branch. Not an Unreal screenshot.*

The [hosted checks](https://github.com/arazmj/driftglass-gp/actions/workflows/portable.yml?query=branch%3Aunreal-engine) compile the portable C++ used by the game. They do **not** compile Unreal modules, run Unreal Editor, cook shaders, validate the on-screen result or produce game binaries. Those steps still need a supported Unreal workstation. No game package or gameplay footage from this engine is claimed here.

## What's in this port

| Mode | Format |
| --- | --- |
| Circuit race | Seven CPU drivers, Cruise / Sport / Pro pace, 1 / 3 / 5 laps |
| Time trial | Personal-best lap and persistent replay ghost per circuit |
| Split screen | Two native local players, independent chase cameras and HUDs, six CPU drivers |
| LAN | Two to eight drivers, one per computer, host-authoritative direct IPv4 over UDP 28472 |

Glasswater Key crosses a suspension bridge above the marina. Saffron Ridge climbs through mesas and solar stations. Ion Harbor winds between towers and neon tunnels. All three carry over the original centerlines, six timed sectors, charge pads and music: **Saltlight**, **Mirage Run** and **Tidal Circuit**.

The Vela, Kestrel and Pulse are [authored meshes](Content/Models), not box cars assembled at runtime. The loader preserves their normals, material groups and four wheel pivots. The renderer uses Unreal procedural mesh sections, clear-coat paint, smoked glazing, metal, emissive light clusters, moving headlamps, shadowed sunlight, sky capture, screen-space reflections and fog. Choose **Clear**, **Rain** or **Mist**; rain changes road roughness and puddle coverage, darkens the sky and adds spray to the view. Weather is visual and doesn't change lap physics.

The [surface artwork](Art/Surfaces) includes 2048×2048 tarmac masks and aggregate normals, plus 1024×1024 water normals. The road's UVs and tangents follow the spline. Tarmac red controls aggregate brightness, green modulates dry roughness and blue controls wet coverage. Puddles smooth the normal map as well as lowering roughness, so reflections don't break up like dry asphalt. Three 4096×2048 sRGB sky panoramas wrap an inward-facing sphere. The sun or moon aligns with each course's directional light. Rain and mist mute the sky and soften the bright disc.

Each race has a skippable three-shot opening. **Watch replay** on the results screen plays the recorded field with camera cuts, pause, seeking, driver selection and half speed. The replay holds the last three minutes in memory. A trial ghost is separate and survives restarts. [Controls and LAN play](PLAYING.txt)

## Build on a supported machine

Use a **preinstalled** standard Unreal Engine 5.8 distribution with the native target platform and the bundled **Procedural Mesh Component**, **Python Editor Script Plugin** and **Editor Scripting Utilities** plugins. Also put Python 3.10+ and `ffmpeg` on `PATH`. FFmpeg only decodes the three original recordings for import. Neither FFmpeg nor Python is a player dependency. Nothing in this repository downloads Unreal, accepts terms or signs in to an Epic account.

| Machine | Toolchain |
| --- | --- |
| Mac | Full Xcode 26.0–26.3 with the macOS SDK and Metal compiler tools. Epic recommends 26.1.1 and excludes 26.4. Apple's supported hosts for 26.1.1 are macOS 15.6 through 26.x, **not macOS 27**. The package targets arm64 and x86_64. |
| Windows x64 | Visual Studio 2022 17.14+ or VS 2026 with Game Development with C++, x64 MSVC tools, Windows SDK 10.0.22621.0+ and the UE prerequisites. See Epic's requirements for the applicable .NET version. |

Use a host with a graphical desktop, a compatible GPU and enough free space for an editor build, the derived data cache, cooked output and staging. These are **native**, not cross-compilation, paths. Run from the project root; change the engine location below to your installation.

**macOS (Bash)**

```bash
export UE_ROOT="/Users/Shared/Epic Games/UE_5.8"
python3 tools/build.py --check
python3 tools/build.py --prepare-only
```

**Windows (PowerShell)**

```powershell
$env:UE_ROOT = 'C:\Program Files\Epic Games\UE_5.8'
python tools/build.py --check
python tools/build.py --prepare-only
```

`--check` verifies local prerequisites only. `--prepare-only` builds `DriftglassGPEditor`, stages the original surface maps, converts the music to PCM, and launches Unreal Editor on the built-in Entry map. The [editor script](tools/prepare_editor.py) creates and saves `/Game/Generated/StartLine` with two PlayerStarts, seven material graphs, six textures and three looping SoundWaves. These engine-serialized files are generated locally rather than fabricated or checked in. **Run preparation before opening `DriftglassGP.uproject` for the first time.** Start a single standalone game; use the game's Split screen or LAN menu, not multiple PIE clients.

To prepare **and package**, run `python3 tools/build.py` on Mac or `python tools/build.py` on Windows. The [build tool](tools/build.py) invokes `RunUAT` with `BuildCookRun`, `-build -cook -stage -pak -archive` and the configured map. Mac uses `-specifiedarchitecture=arm64+x86_64`. It checks architecture, PAK presence and the Mac LAN purpose string, applies a local ad-hoc Mac signature, and runs `-DGPTestRace` in the actual packaged Development executable. It requires the finish marker in the game's log before writing `.build/DriftglassGP-UE58-Mac-Development.zip` or `.build/DriftglassGP-UE58-Win64-Development.zip`. These are local development packages, not notarized or store-ready releases. There is no automated release or self-hosted runner.

References: [Epic Mac requirements](https://dev.epicgames.com/documentation/en-us/unreal-engine/macos-development-requirements-for-unreal-engine?application_version=5.8) · [Apple Xcode compatibility](https://developer.apple.com/xcode/system-requirements/) · [Epic Windows toolchain](https://dev.epicgames.com/documentation/en-us/unreal-engine/setting-up-visual-studio-development-environment-for-cplusplus-projects-in-unreal-engine?application_version=5.8) · [Universal binaries](https://dev.epicgames.com/documentation/en-us/unreal-engine/supporting-universal-binaries-for-macos-in-unreal-engine?application_version=5.8)

## Test without the engine

With Python and a C++20 `clang++` toolchain, run `python3 tests/run.py` and `python3 tests/packaging.py` (use `python` on Windows). `python3 tests/run.py --sanitize` also enables AddressSanitizer and UndefinedBehaviorSanitizer on supported hosts.

The tests compile [the same simulation sources as the Unreal target](Source/DriftglassGP/Private/Sim), not a substitute implementation. They drive three laps per track, test racing lines, difficulty, steering, drift, boost, sector timing, recovery, split finish rules, replay interpolation, camera continuity, ghost validation, audio synthesis, sky UVs and the actual OBJ geometry. The UDP suite connects independent loopback sockets, drops selected packets, compares finish order and times, rematches, verifies disconnect handling and exercises eight active seats plus a refused ninth. It uses native OS sockets in the test process; the game's Unreal Sockets adapter and separate-machine play still require live verification. The packaging tests also check first includes and misplaced function definitions in the Unreal-facing source. This is a structural check, **not** Unreal compilation.

Before a release, build on both targets, inspect the cooked materials, lighting, sound and controller mappings, run a split race and replay, persist and reload a ghost, then run Mac-to-Windows and Windows-to-Mac LAN races. Do not infer those results from portable CI.

## Source and rights

The original project code and art are covered by [LICENSE](LICENSE). Unreal Engine and its tools are not included or licensed by this repository. Use your own authorized installation and review Epic's distribution requirements before distributing an Unreal package.
