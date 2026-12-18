# Driftglass GP · Windows and macOS

## [2.0 Alpha 4 · World Drive](https://github.com/arazmj/driftglass-gp/releases/tag/v2.0.0-alpha.4)

**World Drive** turns two pins on real streets into a timed solo race. Drive north across Lady Bird Lake toward the Texas Capitol, or choose a different district. The three original circuits still have AI, split screen, time trials, ghosts, replays and LAN multiplayer. All three Alpha 4 downloads run natively without Unreal, a browser, a map SDK or an API key.

| Download | Requirements | After extracting the entire ZIP |
| --- | --- | --- |
| [Apple Silicon Mac](https://github.com/arazmj/driftglass-gp/releases/download/v2.0.0-alpha.4/DriftglassGP-WorldDrive-Mac-arm64.zip) | macOS 13+, arm64, Metal | Open `Driftglass GP World Drive.app` |
| [Intel Mac](https://github.com/arazmj/driftglass-gp/releases/download/v2.0.0-alpha.4/DriftglassGP-WorldDrive-Mac-x86_64.zip) | macOS 13+, x86_64, Metal | Open `Driftglass GP Intel.app` |
| [Windows x64](https://github.com/arazmj/driftglass-gp/releases/download/v2.0.0-alpha.4/DriftglassGP-WorldDrive-Windows-x64.zip) | Windows 10/11 x64, Direct3D 11 feature level 11.0 | Open `DriftglassGP.exe` beside `Data` |

Compare the ZIP with its `.sha256` on the release page. The Mac apps are ad-hoc signed, not notarized. The Windows app is unsigned. Follow your operating system's security policies.

![Austin's Congress Avenue Bridge, rendered by the Apple Silicon game](docs/World-Drive.jpg)

*In-game capture from the offline Austin sample. OpenFreeMap · © OpenMapTiles · © [OpenStreetMap contributors](https://www.openstreetmap.org/copyright), ODbL. [Map and terrain credits](World/MAP-DATA.txt).*

**Play:** Press Return or Enter twice for the bundled Austin route. Use W/S to accelerate/brake, A/D to steer, Space to drift, Shift for boost, C to change view, R to recover and Esc to pause or change routes. See the [player guide](World/PLAYING.txt).

**Change Location** offers eight choices: Austin, London, Tokyo, Sydney, Paris, Sao Paulo, Cape Town and Mexico City. Click a row or use Up/Down and Return. For another place, type a city or paste `latitude, longitude` with Cmd-V or Ctrl-V. Clear the search text to restore the list. Browsing and search stay offline until you select a place. Click a bright street for A, then another for B. Drag to pan and scroll to zoom.

**Geography and limits:** Selecting a new district requests a two-by-two area of zoom-14 vector tiles from OpenFreeMap and up to four matching Mapzen elevation tiles. Six recent areas are saved in the [local profile](World/PLAYING.txt). The app does not query GPS or send search text, start/finish pins or a route to a provider; providers can see the tile IDs and network IP. District width varies by latitude, from about 4.9 km at the equator to 4.2 km in Austin and 3.0 km in London. Choose a 120 m to 7 km run within one district. If a scene exceeds the geometry budget, World Drive rebuilds it once with lighter roadside and background detail, without moving either pin. Extremely dense maps, gaps in coverage, inaccessible or disconnected streets, or failed downloads can still prevent a route. Terrain may be unavailable.

The [decoder](World/Tiles.cpp) reads real road lines, names, building footprints and recorded or inferred heights, land use and water. [Routing](World/Routes.cpp) follows mapped directions and checks access, bridges, layers and obstructions. These are **cartographic**, not navigation-grade, data: some restrictions, levels, street names and entrances are missing. [Scenery](World/Streets.cpp) uses those features plus generated facades, street furniture, planting, road markings and selected handcrafted landmarks. There is no photography, traffic simulation, geolocation, turn-restriction database or claim of exact visual reproduction. Weather is visual only. The car stays in an arcade road corridor. The mode is solo and does not upload records.

**Build on Mac:** From the extracted source folder, use Python 3.10+, Xcode with the Metal compiler and FFmpeg. Use the command for your processor. Apple Silicon can also test the Intel executable under Rosetta. For Windows, see the [Direct3D build](#windows-direct3d-11-edition).

```bash
export DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer
python3 tools/build_world.py --arch arm64 --frames .build/AustinFrames --extract .build/WorldDrive
python3 tools/build_world.py --arch x86_64 --frames .build/IntelFrames --extract .build/WorldDriveIntel
```

The script builds a single-architecture application, checks signatures, minimum OS, assets, notices and dependencies, creates the ZIP and `.sha256` in `.build`, extracts the ZIP, then runs the game offscreen. It exercises the original circuit and loopback checks plus Austin routes, invalid inputs, restrictions, map interaction, controls, restart and the finish. Use a new directory for every capture and extraction. On a GPU-less build runner replace `--frames DIRECTORY` with `--cpu-only`. To recheck a **trusted** ZIP with its matching checksum and explicitly request the London test district, run:

```bash
python3 tools/build_world.py --arch arm64 --verify .build/DriftglassGP-WorldDrive-Mac-arm64.zip --frames .build/LiveFrames --live
```

The optional live path uses the local `WorldTestCache` beside the frames directory, or downloads the district if absent. It drives across Westminster Bridge to Whitehall and checks offline reuse. These automated runs do not open a foreground window or read a player profile. They are not real-time frame-rate measurements.

An offline regression also builds a 6.56 km East Austin course. To reproduce another long drive offscreen, pass `--world-route` to the extracted executable with a new output folder, a city query and two decimal `lat,lon` pairs. It reads only bundled data or `WorldTestCache` beside that folder, never the player cache or the network. For example:

```bash
".build/WorldDrive/Driftglass GP World Drive.app/Contents/MacOS/DriftglassGPWorld" --world-route .build/LongRun "Austin, TX" 30.245434,-97.731067 30.261127,-97.715472
```

**Separate data terms:** OpenFreeMap · © OpenMapTiles · © OpenStreetMap contributors, [ODbL 1.0](https://opendatacommons.org/licenses/odbl/1-0/). GeoNames city lookup is [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). Mapzen Terrain Tiles include USGS and other credited sources. See [map data terms, original sources and changes](World/MAP-DATA.txt). The original project MIT license does not relicense geographic data. `World/Data` includes the reproducible Austin and city snapshot. Only if it is absent, `python3 tools/world_data.py --download-austin` explicitly fetches a fresh snapshot, which can differ from this one.

## Circuit racing and previous editions

Alpha 4 shares the C++ simulation, models and music with [Alpha 3 on Apple Silicon](https://github.com/arazmj/driftglass-gp/releases/tag/v2.0.0-alpha.3), [Intel Mac](https://github.com/arazmj/driftglass-gp/releases/tag/v2.0.0-alpha.3-intel) and [Windows](https://github.com/arazmj/driftglass-gp/releases/tag/v2.0.0-alpha.3-windows). The earlier Apple Silicon download uses Unreal Engine 5.9, not the standalone World Drive renderer. The preserved [v1.0.0 downloads](https://github.com/arazmj/driftglass-gp/releases/tag/v1.0.0) are for the original engine and cannot join this version's LAN sessions. Use matching builds for LAN.

![Glasswater Key from the chase camera in Driftglass GP](docs/Glasswater-Key.jpg)

*In-game capture from the packaged Unreal build on Apple Silicon. [Saffron Ridge at sunset](docs/Saffron-Ridge.jpg) · [Ion Harbor in the rain](docs/Ion-Harbor.jpg) · [Two-player race](docs/Split-Screen.jpg)*

**Builds:** The Alpha 3 arm64 Development package was built locally with UE 5.9.0 and Xcode 27.3. The **Unreal** targets for Linux and Windows remain unverified. The standalone [Windows](https://github.com/arazmj/driftglass-gp/actions/workflows/windows.yml) and [Mac](https://github.com/arazmj/driftglass-gp/actions/workflows/intel.yml) jobs use standard GitHub-hosted runners without Unreal.

## What's in this port

| Mode | Format |
| --- | --- |
| Circuit race | Seven CPU drivers, Cruise / Sport / Pro pace, 1 / 3 / 5 laps |
| Time trial | Personal-best lap and persistent replay ghost per circuit |
| Split screen | Two native local players, independent chase cameras and HUDs, six CPU drivers |
| LAN | Two to eight drivers, one per computer, host-authoritative direct IPv4 over UDP 28472 |

Glasswater Key crosses a suspension bridge above the marina. Saffron Ridge climbs through mesas and solar stations. Ion Harbor winds between towers and neon tunnels. All three carry over the original centerlines, six timed sectors, charge pads and music: **Saltlight**, **Mirage Run** and **Tidal Circuit**.

The Vela, Kestrel and Pulse are [original models](Content/Models) ([offline Blender lineup](docs/Driftglass-Lineup.jpg)). The loader shares vertices within a surface without welding hard edges, paint seams or wheel pivots. The cars use clear-coat paint, tinted reflective glass, model-specific plates and exhausts, tyre contact shadows, brake lights and moving headlamps. The lower chase camera follows the car between simulation ticks. Each split-screen camera frames its own driver.

Choose **Clear**, **Rain** or **Mist**. Rain beads on the body and glass, pools on the asphalt and produces tyre spray. Wet surfaces reflect nearby objects using screen-space reflections; the sky capture and panoramic glass reflections supply distant detail. Weather does not change lap physics. No hardware ray tracing or baked lightmaps are required.

**Settings → 3D resolution** (Unreal) or **3D detail** (standalone) controls the scene separately from the native-resolution HUD. Auto limits the single-player scene to at most the pixel count of 1920×1080, with lower budgets for integrated GPUs and split screen. Native favors detail; Fast reduces GPU load. The choice persists across launches.

The [original texture maps](Art/Surfaces) use two scales of road detail. The full-width RoadWear tile stores rubber and repairs, water coverage and polish in RGB. Tarmac and Aggregate add fine grain and normals along the spline. Puddles flatten those normals and reduce roughness. Strata supplies layered stone relief, Frond uses alpha cutouts, Circuit carries the track signs and plates, Glazing lights the harbor windows, and Veil contains the effects masks. Beads stores droplet slopes and coverage. The three 4096×2048 panoramas share the sun or moon bearing with the directional light.

Each circuit race has a skippable three-shot opening. **Watch replay** on the results screen plays the recorded field with camera cuts, pause, seeking, driver selection and half speed. The replay holds the last three minutes in memory. A trial ghost is separate and survives restarts. Controls and LAN play: [Alpha 4](World/PLAYING.txt) · [Unreal](PLAYING.txt).

## Windows Direct3D 11 edition

**Players:** Compare `Get-FileHash .\DriftglassGP-WorldDrive-Windows-x64.zip -Algorithm SHA256` in PowerShell with the downloaded checksum. Use **Extract All** and open **DriftglassGP.exe** beside `Data`. No Unreal, redistributable, launcher or codec installation is needed.

![A Vela drafting the field on Saffron Ridge in the Windows Direct3D 11 edition](docs/Windows-DX11.jpg)

*Actual offscreen frame from the packaged Windows game, rasterized by Direct3D 11 WARP on the hosted Windows runner.*

Use WASD to drive, Space to drift, Shift for boost, C to change cameras and F11 for fullscreen. The [game guide](World/PLAYING.txt) covers P2, XInput controllers, replay controls and hosting on a trusted LAN. Use matching Windows builds for LAN; mixed editions and separate PCs have not been tested. Settings and personal-best ghosts live in `%LOCALAPPDATA%\Driftglass GP`.

The [Win32 app](Windows) shares the [desktop game, scene, lighting and HUD](Desktop) with Intel Metal. It uses Shader Model 5, HDR scene targets, optional multisampling, shadow maps, wet-surface reflections, a native-resolution system-font atlas and XAudio2. The standalone lighting, motion effects and detail presets differ from Unreal. Normal play uses hardware Direct3D 11. The automated rendering check uses Microsoft's WARP software device, not a physical graphics card.

**Build:** Use a VS 2022 x64 Native Tools Command Prompt with the Desktop C++ workload and a Windows 10/11 SDK including `fxc` and `rc`. Put 64-bit Python 3.10+, ImageMagick 7 and FFmpeg on `PATH`. Run from the project root:

```bat
python tools\build_windows.py --frames .build\WindowsFrames
```

The build embeds compiled shaders and the icon, statically links the C++ runtime, creates the ZIP, extracts it and runs the extracted game. It checks the PE architecture, system DLLs, assets, notices, XAudio2 engine, saved ghost, replay and a UDP race with rematch and disconnect. It also runs a complete WARP circuit lap and two Austin routes, captures frames from the production renderer, and exercises a hidden Win32 window, input and DXGI presentation. Add `--live` to explicitly test the London download. The game uses a disposable profile for these checks. They do not measure GPU performance, audio output or physical gamepad behavior.

Find the ZIP and checksum under `.build`. Omit `--frames` to discard the previews, or use a new directory on each run. To retest **trusted** matching bytes rather than rebuilding, keep the checksum next to the ZIP and run:

```bat
python tools\build_windows.py --verify .build\DriftglassGP-WorldDrive-Windows-x64.zip --frames .build\WindowsRecheck
```

## Intel Mac edition

**Players:** Verify the downloaded ZIP with `shasum -a 256 -c DriftglassGP-WorldDrive-Mac-x86_64.zip.sha256`, extract it, and open **Driftglass GP Intel.app**. No developer tools or engine installation are needed. See the [controls and LAN guide](World/PLAYING.txt).

![A race in the Intel Metal edition](docs/Intel-Metal.jpg)

*Actual offscreen frame from the x86_64 app under Rosetta on Apple Silicon. This exercises Metal on the host GPU, not the performance or driver compatibility of a physical Intel or AMD GPU.*

UE 5.9 requires an Apple-family GPU on Mac. This separate [AppKit and MetalKit target](Intel) builds the same [C++ simulation](Source/DriftglassGP/Private/Sim) and loads the original Alpha 3 models, tracks, skies, textures and music. It includes circuit races, time trials with saved ghosts, split screen, direct-IP LAN and replays. Use matching Intel builds for LAN; mixed-edition network play has not been verified. Profiles are separate from Unreal. The native forward renderer uses Metal 2.3 shaders, shadow maps, optional multisampling, wet-road reflections and a Core Text HUD. Its lighting, motion effects and quality presets differ from Unreal's.

Use `tools/build_world.py --arch x86_64` as above. To run the full game checks against a trusted Intel CI package on a Mac with a GPU:

```bash
python3 tools/build_world.py --arch x86_64 --verify .build/DriftglassGP-WorldDrive-Mac-x86_64.zip --frames .build/CIFrames
```

## Unreal Engine builds

Build on the target OS with an existing **Unreal Engine 5.9.0** installation, its native platform support, and the bundled **Procedural Mesh Component**, **Python Editor Script Plugin** and **Editor Scripting Utilities**. Set `UE_ROOT` to the folder **containing** `Engine`, outside the game checkout. Put Python 3.10+ and `ffmpeg` on `PATH`. FFmpeg converts the original recordings for import. Neither FFmpeg nor Python is a player dependency.

| Machine | Toolchain |
| --- | --- |
| Linux x86_64 | Ubuntu 22.04 or Rocky Linux 8 class system, glibc 2.28+, non-root account, `tar`, X11/Wayland and a working Vulkan GPU. Use UE's `v26_clang-20.1.8-rockylinux8` native toolchain from `Setup.sh`, or set `LINUX_MULTIARCH_ROOT` to that SDK's directory containing `x86_64-unknown-linux-gnu`. |
| macOS arm64 | This build targets a macOS 27.x Apple Silicon host. Use arm64 Python, full Xcode 27.x, macOS 27 SDK and Metal tools (`metal` and `metallib`). The 5.9.0 Apple SDK manifest has an upper bound of 27.9.0. Installations outside these build guards are not tested here. |
| Windows x64 | 64-bit Python. Visual Studio 2022 17.14+ or VS 2026 with Game Development with C++, a UE-supported x64 MSVC toolset (e.g. 14.44.35211+ in the 14.44 family), SDK 10.0.22621.0+, UE prerequisites and a DX12 GPU. |

Use an interactive graphics session and allow disk space for Unreal, its build products and derived data, a cooked game, and an extracted copy. A source engine needs substantially more space than a standard hosted runner. UnrealBuildTool remains the authority for compiler and SDK compatibility.

### Preparing a source engine

Skip this section if the editor is already built. On an authorized host, obtain Epic's **5.9.0-release** source separately. From the **engine** root, run the native prerequisite setup, generate project files and build the editor and helpers. For example:

| Host | Setup | Build |
| --- | --- | --- |
| Linux | `./Setup.sh` then `./GenerateProjectFiles.sh` | `make ShaderCompileWorker UnrealLightmass InterchangeWorker UnrealPak UnrealEditor` |
| macOS | `./Setup.command` then `./GenerateProjectFiles.command` | `Engine/Build/BatchFiles/Mac/Build.sh UnrealEditor Mac Development -architecture=arm64` |
| Windows | `Setup.bat` then `GenerateProjectFiles.bat` | `Engine\Build\BatchFiles\Build.bat UnrealEditor Win64 Development` |

Ensure ShaderCompileWorker, UnrealPak and the platform's UAT dependencies are installed or built. Finish platform setup and licensing outside CI. Do not put Epic source, account tokens or signing keys in this repository. The project scripts do not download the engine.

### Building the game

Run these from the **game** root. Substitute the actual installation path. To build just the editor module and content, replace the last command with `python3 tools/build.py --prepare-only` (`python` on Windows).

**Linux or macOS (Bash)**

```bash
export UE_ROOT="/path/to/UnrealEngine"
python3 tools/build.py --check
python3 tools/build.py
```

**Windows (PowerShell)**

```powershell
$env:UE_ROOT = 'C:\Program Files\Epic Games\UE_5.9'
python tools/build.py --check
python tools/build.py
```

`--check` verifies local prerequisites only. `--prepare-only` builds `DriftglassGPEditor`, stages the original surface maps, converts the music to PCM, and launches Unreal Editor on the built-in Entry map. The [editor script](tools/prepare_editor.py) creates and saves `/Game/Generated/StartLine` with two PlayerStarts, the material graphs and textures in the [asset manifest](tools/assets.py) and three looping SoundWaves. These engine-serialized files are generated locally rather than fabricated or checked in. **Run preparation before opening `DriftglassGP.uproject` for the first time.** Start a single standalone game; use the game's Split screen or LAN menu, not multiple PIE clients.

The [build tool](tools/build.py) invokes `RunUAT BuildCookRun` with the project, target, architecture, StartLine map and `-build -cook -stage -pak -iostore -package -archive -nodebuginfo`. It verifies the launcher, native executable (ELF x86_64, arm64 Mach-O or PE32+ x64), executable permissions and cooked PAK/IoStore data. It rejects source, editor programs and non-portable links. Mac builds enable Retina rendering, include a LAN purpose string and are ad-hoc signed, not notarized. Windows builds are unsigned.

The script **extracts the archive and starts that copy** with `-DGPTestRace`. It verifies the packaged instructions, license and third-party notices. On Mac it strips local debug symbols before signing and rejects embedded checkout or home paths in the extracted files. Only a clean exit and a fresh lap finish marker in `Saved/Driftglass/packaged-lap.log` allow the archive and its `.sha256` sidecar into `.build/`. The diagnostic drives one lap with sound disabled and a separate user directory. On Mac, preparation and the lap render offscreen with Metal. This does not replace an interactive or multiplayer playtest.

| Archive in `.build/` | After verifying the checksum and extracting the entire archive |
| --- | --- |
| `DriftglassGP-UE59-Linux-x86_64-Development.tar.gz` | Run `./DriftglassGP.sh`. Preserve filesystem permissions. |
| `DriftglassGP-UE59-macOS-arm64-Development.zip` | Open `DriftglassGP.app`. |
| `DriftglassGP-UE59-Windows-x64-Development.zip` | Run `DriftglassGP.exe` from the extracted root. |

## GitHub Actions

The [Direct3D 11 workflow](.github/workflows/windows.yml) runs on standard `windows-2022` for relevant `unreal-engine` pushes or manual dispatch on that branch in a public repository. By default the game checks use only the bundled map. To test a download, choose **Run workflow** and enable **Download the London district and check offline reuse**. It uploads the playable ZIP and SHA-256 together, and the actual WARP captures as a **separate** frames artifact. It does not publish releases.

The [Mac workflow](.github/workflows/intel.yml) uses GitHub-hosted `macos-15-intel` and `macos-15` runners in this public repository, with no Unreal installation. It builds and signs both apps on relevant `unreal-engine` pushes or manual dispatch, tests shared game code and each extracted app's CPU, map and loopback paths, and uploads the ZIP and SHA-256 sidecar as an artifact. This is not a GPU test or a GitHub release. Run the separate Metal check above on GPU hardware before distribution.

The [portable workflow](.github/workflows/portable.yml) runs on ordinary GitHub-hosted Ubuntu, macOS and Windows runners for branch pushes and pull requests. It never requests a machine with engine access or uploads a game. The [native workflow](.github/workflows/native.yml) is separate, manual and limited to the repository owner on the trusted `unreal-engine` default branch. It does not run on PRs, tags or pushes, and does not publish releases.

Unreal packages require **dedicated, disposable, isolated** runners with the above prerequisites, `UE_ROOT` in the runner process environment, and labels `self-hosted`, `driftglass-ue59` plus the OS and architecture (`Linux`/`X64`, `macOS`/`ARM64`, `Windows`/`X64`). Use the protected `ue-native` environment restricted to the default branch with reviewer approval. Do not attach personal machines or grant a public PR access to a runner. Runner labels are not an access control: restrict the runner pool to this reviewed workflow and ref outside the repository, or leave native jobs disabled. Keep build hosts free of personal data, source credentials and production signing keys.

1. Confirm each requested machine is online, idle and reserved for this exact commit. Set its **non-secret repository variable** `UE59_LINUX_SHA`, `UE59_MACOS_SHA` or `UE59_WINDOWS_SHA` to the full trusted commit SHA. Leave unavailable platforms unset. These are explicit operator reservations, not an automatic check of GitHub's runner inventory.
2. Choose **Actions → Native games → Run workflow** and select one OS or `all`. A hosted preflight rejects missing or stale reservations before scheduling any native job. `all` needs all three reservations. Clear reservations on completion or loss of capacity.
3. Each successful job verifies its checksum and uploads **only** the archive and sidecar under a unique platform, SHA, run and attempt name. Download the artifact and extract the GitHub wrapper first. Verify the inner archive with `sha256sum -c <file>.sha256` on Linux, `shasum -a 256 -c <file>.sha256` on macOS, or compare `Get-FileHash <file> -Algorithm SHA256` with the sidecar on Windows.

References: [Epic Linux requirements](https://dev.epicgames.com/documentation/en-us/unreal-engine/linux-development-requirements-for-unreal-engine?application_version=5.9) · [Apple Xcode compatibility](https://developer.apple.com/xcode/system-requirements/) · [Epic Windows toolchain](https://dev.epicgames.com/documentation/en-us/unreal-engine/setting-up-visual-studio-development-environment-for-cplusplus-projects-in-unreal-engine?application_version=5.9) · [Mac architecture options](https://dev.epicgames.com/documentation/en-us/unreal-engine/supporting-universal-binaries-for-macos-in-unreal-engine?application_version=5.9)

## Test without the engine

With Python and a C++20 `clang++` toolchain, run `python3 tests/run.py` and `python3 tests/packaging.py` (use `python` on Windows). `python3 tests/run.py --sanitize` also enables AddressSanitizer and UndefinedBehaviorSanitizer on supported hosts.

The tests compile [the same simulation sources as the Unreal target](Source/DriftglassGP/Private/Sim), not a substitute implementation. They drive three laps per track, test racing lines, difficulty, steering, drift, boost, sector timing, recovery, split finish rules, replay interpolation, camera continuity, ghost validation, audio synthesis, sky UVs and the actual OBJ geometry. The UDP suite connects independent loopback sockets, drops selected packets, compares finish order and times, rematches, verifies disconnect handling and exercises eight active seats plus a refused ninth. It uses native OS sockets in the test process; the game's Unreal Sockets adapter and separate-machine play still require live verification. The packaging tests also check first includes and misplaced function definitions in the Unreal-facing source. This is a structural check, **not** Unreal compilation.

Before a release, build on all three targets, inspect the cooked materials, lighting, sound and controller mappings, run a split race and replay, persist and reload a ghost, then run mixed-platform LAN races with each OS as host. Do not infer those results from portable CI.

## Source and rights

The original project code and art are covered by [LICENSE](LICENSE). Unreal Engine and its tools are not included or licensed by this repository. Use your own authorized installation and review Epic's distribution requirements before distributing an Unreal package.
