# Driftglass GP

An original 3D arcade racer for **macOS and Windows**. Chase a lap record, share a keyboard with a friend or run a private race for up to eight drivers.

[Download the game](https://github.com/arazmj/driftglass-gp/releases) · [Native builds](https://github.com/arazmj/driftglass-gp/actions/workflows/native.yml) · [Quick-start guide](PLAYING.txt)

![The pack racing across the suspension bridge on Glasswater Key](docs/glasswater-key.png)

## Play

Extract the whole ZIP. You do **not** need Godot, a browser or a login to play.

| Download | How to run |
| --- | --- |
| macOS universal | Open `Driftglass GP.app`. The app contains Apple silicon and Intel binaries. It is ad-hoc signed, not notarized. |
| Windows x64 | Run `Driftglass GP.exe`. Keep `Driftglass GP.pck` alongside it. The executable is unsigned. |

Use a current graphics driver with OpenGL 3.3 support. Gatekeeper or SmartScreen may warn about or block an unrecognized build. Use the official downloads, check the release checksums and follow your device's security policies.

Use **arrows** to navigate and change options, **Enter** to select, and **Esc** to go back. You can also click, or use a pad's D-pad and A/B buttons.

| Mode | Race format |
| --- | --- |
| Circuit race | Seven CPU rivals. Choose Cruise, Sport or Pro pace and 1, 3 or 5 laps. |
| Time trial | Set a personal best on each track. A translucent ghost replays your fastest lap, including after restarting the game. |
| Split screen | Two drivers share one computer, with separate cameras and HUDs, against six CPU rivals. Set the second car on the race setup screen. |
| LAN multiplayer | Two to eight computers, one driver per machine. The host selects the circuit and lap count. |

![Two-player split-screen racing on Saffron Ridge](docs/saffron-split.png)

## Driving

| Action | Driver 1 | Driver 2 | Gamepad |
| --- | --- | --- | --- |
| Steer | A / D | Left / Right | Left stick |
| Accelerate / brake | W / S | Up / Down | RT / LT |
| Drift | Space | Comma | A |
| Boost | Shift | Period | X |
| Cycle chase, high and bonnet views | C | M | Y |
| Recover to track center | R | Slash | B |
| Pause or race menu | Esc or P | Esc or P | Start |

Arrows also work for a single driver. Pads use connection order and Xbox-style button labels. Some keyboards drop simultaneous key presses; try a pad or enable **Auto throttle**. **F11** toggles fullscreen. Settings also include reduced motion, camera, music and effects levels.

Hold drift while steering at speed, then release after half a second for a burst. Follow a rival closely to recharge, or drive over cyan arrows for an immediate kick and extra boost. Spend it on straights. This is a forward-only arcade circuit: the shoulders slow you down and recovering costs speed. Each lap requires all six sectors in order.

In **Garage**, choose the balanced Vela, the faster Kestrel or the agile Pulse, pick one of eight paints, and edit your callsign.

| Garage and menus | Time trial at Ion Harbor |
| --- | --- |
| ![The Vela in Volt paint on the main menu](docs/main-menu.png) | ![Chasing a charge pad on the night circuit](docs/ion-harbor.png) |

## Host or join a LAN race

1. Use the same game version on a **trusted network**. On one machine, choose **LAN multiplayer → Host a race**. Share the displayed LAN IP for the active network with your friends.
2. On each other machine, select **Join by IP**, type the address without a port and press Enter. If an address is already saved for this session, select **Host IP** to edit it. Allow local network access if prompted. If the first attempt times out, retry **Join by IP**.
3. The host checks the roster, picks a course and laps, then chooses **Start race**. Duplicate names and paint colors are adjusted in the lobby. At the results screen the host can send everyone **Back to lobby** for a rematch.

The host must be reachable on **UDP 28472**. Check the host's private-network firewall permission and make sure the Wi-Fi network allows clients to communicate. The game uses direct ENet connections, not public matchmaking, NAT traversal or an authenticated relay. Do not expose the session to untrusted networks.

The host runs the simulation, validates checkpoints and determines results. Opening the menu does **not** pause a LAN race. A departing driver retires; host loss ends the session. Join between races, not during a race. In split-screen and LAN play, the first human to finish starts a 30-second finish window for the others.

<details>
<summary>View a race from the joining computer</summary>

![A connected guest chasing the host on Saffron Ridge](docs/lan.png)

</details>

## Run or build from source

Open `game/project.godot` in the standard **[Godot 4.5.1](https://github.com/godotengine/godot/releases/tag/4.5.1-stable)** editor and press F5. The project uses the Compatibility renderer and GDScript. No plug-ins or .NET SDK are required.

For a standalone native ZIP, run the following from the repository root on the target OS. Use Python 3.9 or newer and `curl`; macOS also needs Apple's command line tools.

| Host | Command | Output |
| --- | --- | --- |
| macOS | `python3 tools/build.py` | `.build/Driftglass-GP-1.0.0-macOS-universal.zip` |
| Windows | `python tools/build.py` | `.build/Driftglass-GP-1.0.0-Windows-x64.zip` |

The script downloads the official editor and export templates, verifies their SHA-256 digests, and extracts the native templates under `.tools/`. Allow several GB for first-time setup. It imports resources, exercises race logic and input, exports a release build, drives a full headless lap in the **exported executable**, then packages the game, instructions and licenses. Alternatively, install matching templates in Godot and use the `macOS` or `Windows Desktop` export preset.

The [GitHub Actions workflow](.github/workflows/native.yml) runs these builds on separate hosted macOS and Windows machines from the same revision. Each artifact contains the named ZIP. The Mac runner also exercises two independent ENet processes on loopback. For local network checks after building, substitute your editor executable for `GODOT` below:

```text
python3 tests/lan_pair.py GODOT
python3 tests/lan_pair.py GODOT --full
```

Use `python` on Windows. The first check runs a full race, compares results, rematches, disconnects and reconnects. The second starts a host and seven clients and checks distinct seats and input from every driver. Both require the game port to be free. These are local checks, not a substitute for testing separate machines on your network.

Settings and lap ghosts are local to the `Driftglass GP` folder in Application Support on macOS or `%APPDATA%` on Windows.

## Credits and license

The cars, scenery, interface and effects are generated in the game. Its original circuit music is **Saltlight** (Glasswater Key), **Mirage Run** (Saffron Ridge) and **Tidal Circuit** (Ion Harbor). Screenshots above are captured from gameplay.

Driftglass GP is released under the [MIT license](LICENSE). The game uses [Godot Engine](https://godotengine.org/license/); native packages include Godot's license and third-party notices.
