# Driftglass GP · Unreal Engine 5.9.0 and Intel Mac Metal

An original arcade racer for **Apple Silicon and Intel Macs**, also targeting Linux x86_64 and Windows x64. On Intel Macs, use the [standalone Metal edition](#intel-mac-edition) rather than the Apple Silicon Unreal app. The preserved [v1.0.0 downloads](https://github.com/arazmj/driftglass-gp/releases/tag/v1.0.0) are for the original engine and cannot join this version's LAN sessions.

![Glasswater Key from the chase camera in Driftglass GP](docs/Glasswater-Key.jpg)

*In-game capture from the packaged Unreal build on Apple Silicon. [Saffron Ridge at sunset](docs/Saffron-Ridge.jpg) · [Ion Harbor in the rain](docs/Ion-Harbor.jpg) · [Two-player race](docs/Split-Screen.jpg)*

**Build status:** The macOS arm64 Development package was built locally with UE 5.9.0 and Xcode 27.3. The extracted game completed a timed lap on Metal. Native Linux and Windows packages remain unverified. [Hosted checks](https://github.com/arazmj/driftglass-gp/actions/workflows/portable.yml) exercise shared C++ and packaging tests on three operating systems, not Unreal. The separate [native game jobs](https://github.com/arazmj/driftglass-gp/actions/workflows/native.yml) require provisioned Unreal machines.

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

**Settings → 3D resolution** controls the scene separately from the native-resolution HUD. Auto renders the single-player scene at full resolution up to the pixel count of 1920×1080, then scales with display size. In split screen, Auto caps the combined scene at the equivalent of 870p. Native 100% favors detail; Fast 50% renders at half width and height. The choice persists across launches.

The [original texture maps](Art/Surfaces) use two scales of road detail. The full-width RoadWear tile stores rubber and repairs, water coverage and polish in RGB. Tarmac and Aggregate add fine grain and normals along the spline. Puddles flatten those normals and reduce roughness. Strata supplies layered stone relief, Frond uses alpha cutouts, Circuit carries the track signs and plates, Glazing lights the harbor windows, and Veil contains the effects masks. Beads stores droplet slopes and coverage. The three 4096×2048 panoramas share the sun or moon bearing with the directional light.

Each race has a skippable three-shot opening. **Watch replay** on the results screen plays the recorded field with camera cuts, pause, seeking, driver selection and half speed. The replay holds the last three minutes in memory. A trial ghost is separate and survives restarts. [Controls and LAN play](PLAYING.txt)

## Intel Mac edition

**Players:** Choose `DriftglassGP-Intel-Mac-x86_64.zip` for an Intel Mac with macOS Ventura 13 or later and a Metal-capable GPU. Verify the downloaded ZIP with `shasum -a 256 -c DriftglassGP-Intel-Mac-x86_64.zip.sha256`, extract it, and open **Driftglass GP Intel.app**. The app is ad-hoc signed, not notarized. No developer tools or engine installation are needed. See the [Intel controls and LAN guide](Intel/PLAYING.txt).

![A race in the Intel Metal edition](docs/Intel-Metal.jpg)

*Actual offscreen frame from the x86_64 app under Rosetta on Apple Silicon. This exercises Metal on the host GPU, not the performance or driver compatibility of a physical Intel or AMD GPU.*

UE 5.9 requires an Apple-family GPU on Mac. This separate [AppKit and MetalKit target](Intel) builds the same [C++ simulation](Source/DriftglassGP/Private/Sim) and loads the original Alpha 3 models, tracks, skies, textures and music. It includes circuit races, time trials with saved ghosts, split screen, direct-IP LAN and replays. Use matching Intel builds for LAN; mixed-edition network play has not been verified. Profiles are separate from Unreal. The native forward renderer uses Metal 2.3 shaders, shadow maps, optional multisampling, wet-road reflections and a Core Text HUD. Its lighting, motion effects and quality presets differ from Unreal's.

**Build:** On a Mac with Xcode and its Metal tools, Python 3.10+ and FFmpeg, run from the project root. Apple Silicon build hosts need Rosetta to execute the Intel checks. Omit the first command if Xcode is already selected. Use a new output folder for every GPU run.

```bash
export DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer
python3 tools/build_intel.py --metal-check .build/IntelFrames
```

The script compiles and signs a thin x86_64 app, checks its deployment target, system libraries, packaged assets and licenses, extracts the ZIP and runs the app's CPU and loopback checks. It writes the ZIP and sidecar to `.build/`. Omit `--metal-check .build/IntelFrames` on a GPU-less host. `--metal-check` renders a full AI-driven lap and captures the race, garage, replay, split views and other venues without opening a window or using a player profile. For a **trusted** matching CI build, extract GitHub's artifact wrapper and run the following against its inner ZIP with the checksum beside it. This executes the extracted game, not a rebuild.

```bash
python3 tools/build_intel.py --verify /path/to/DriftglassGP-Intel-Mac-x86_64.zip --metal-check .build/CIFrames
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

The [Intel Mac workflow](.github/workflows/intel.yml) uses a standard GitHub-hosted `macos-15-intel` runner in this public repository, with no Unreal installation. It builds and signs the Intel app on relevant `unreal-engine` pushes or manual dispatch, tests shared game code and the extracted app's CPU and real loopback multiplayer paths, and uploads the ZIP and SHA-256 sidecar as an artifact. This is not a GPU test or a GitHub release. Run the separate Metal check above on GPU hardware before distribution.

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
