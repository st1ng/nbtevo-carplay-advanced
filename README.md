# nbtevo-carplay-advanced

> **Work in progress (1.6.0 beta).** This branch builds on `clusterhud-client`. Turn arrows go through
> [clusterhud](https://github.com/st1ng/clusterhud-service) by default, and the HUD and cluster map is new. Neither the
> clusterhud path nor most of the map has run on a real head unit yet, so do not install this branch on a car you depend on.
> Releases are on `main`.

Apple CarPlay add-ons for the BMW / MINI **NBT Evo** head unit (iDrive 5 and iDrive 6). They show up as a **CarPlay Advanced
Settings** menu in Media/Radio:

- **Full-screen CarPlay** on iDrive 5, without the side panel.
- The iPhone's **turn arrows in the cluster and the head-up display**, where the BMW navigation would draw its own.
- A live **CarPlay map, or the iPhone's turn card, in the HUD or the cluster** (beta).
- **iDrive controller** additions: knob tilts, knob zoom and the touchpad in CarPlay.

It is an HMI plugin plus a few small libraries that hook into the head unit's own processes while it runs. One line is added to
the boot script; no other system file is replaced or patched on disk. One installer script puts it on (and takes it off) over the
car's ENET connection, and backs up everything it touches first.

> **Disclaimer.** This project is for **educational purposes only**. Run it only on a car you own, at your own risk: you alone are
> responsible for whatever it does to your head unit, your car and its warranty, and for using it in line with the law where you
> drive. Never operate it while driving. It comes with no warranty of any kind (see [LICENSE](LICENSE)).

## The menu

```
Media/Radio > CarPlay Advanced Settings
  Full-screen CarPlay
  ─────
  Turn arrows >                  Turn arrows in cluster and HUD
                                 Arrow style:   Fill toward the turn / Blink near the turn
                                 Effect colour: Automatic / Grey / Black
  HUD and cluster map (beta) >   Use map or turn card
                                 Show:          Map in HUD / Map in cluster / Turn card in HUD
                                 Map settings:  Map size > / Map scale > / Map detail > / Map colours >
                                                Keep map near turns / Black map background
                                 Tester options >
  ─────
  Car and HUD type >             Automatic / BMW 6WA cluster / BMW 6WB cluster / BMW 6WB cluster + HUD /
                                 BMW 6WB, HUD only / MINI
  iDrive controller >            Knob tilts in CarPlay / Turn knob to zoom map / Reverse zoom direction
                                 Touchpad >   Use touchpad / Tap to click / Two-finger tap goes back /
                                              Touchpad sensitivity > (Low, Medium, High)
  ─────
  Restart CarPlay
  Restart to apply
```

Every row has a short description on the right of the screen while it has the focus. Each feature page starts with its on/off
row and greys out the rest while that is off.

**One plugin for every car.** The menu shows only what the car can use, decided when the HMI starts:

- With the **full install on a known HMI build** (iDrive 5, list below), every row is there.
- With the **turn-by-turn install** (`--hud`, the default on iDrive 6), or on an HMI build the plugin does not know, nothing in the
  HMI's code is patched. The knob tilts, knob zoom, the touchpad's tap and two-finger rows are left out, and so is *iDrive
  controller* when nothing is left on its page.
- *Full-screen CarPlay* then shows only where the car is coded with `CARPLAY_FULLSCREEN` and the plugin knows that HMI's layout
  well enough to widen it (below).
- *Touchpad* shows on iDrive 6 with the turn-by-turn install: there it adds the touchpad section some software lacks
  (issue #29).

The HMI shows app plugins only when the car is coded for apps (A4A). Without that, the turn arrows still work with their default
settings.

**Restart CarPlay** ends the running CarPlay session so a fresh one starts. Turn-arrow settings then apply without a reboot;
Android Auto and the rest of the head unit are not touched. It goes to the home screen first, so CarPlay comes back over the
home screen rather than over this menu (#51). **Restart to apply** restarts the head unit, which most other rows need.

**Save logs to USB** (Tester options) copies the logs to the USB stick in the car (`carplay-advanced.log`,
`-connectivity.log`, `-mm-ipod.log` and the drop recorder's `-drops.log`; with an Ethernet KOMBI and `--cluster kombi` the `-mm-ipod.log` also gets
lines of BMW's own CarPlay software, `bmw: ...`, with Wi-Fi, Bluetooth and names filtered out as far as they can be recognised), from the start of each log, so a stick plugged in after a
problem is early enough. It also turns on the detailed lines, after *Restart to apply*. The detailed logs contain the street names
of your routes: look through them before you post them. Untick it and wait a few seconds before you pull the stick. Without the
menu (iDrive 6 not coded for apps, turn-by-turn install) the copy runs inside CarPlay's session process instead, while CarPlay is
connected: switch it on over SSH with `echo 1 > /net/hu-omap/fs/sda1/opt/hmi/data/ID5/carplaymenu/usb_log`, then connect CarPlay
with a stick plugged in.

**Why did CarPlay disconnect?** While *Save logs to USB* is on (with the menu plugin and the turn arrows), `carplay-advanced-drops.log`
gets a report each time a CarPlay session ends: the time, how long the iPhone had been silent, the packets of the last minute, the
head unit's own Wi-Fi, Bluetooth and CarPlay messages around it, and how long the reconnect took. Switching the ignition off gives a
report too. Passwords, addresses and names are masked as far as they can be recognised: look through it before you post it. Without
the menu (iDrive 6 not coded for apps) there are no such reports.

**Position feed restart** (no menu row): when the car stops sending its position to the iPhone during a route although the
iPhone still wants it, the feed is started again after 10 s. Experimental; the file `no_pos_restart` next to the switches turns it
off.

A **safe mode** protects the car. After three failed boots in a row with the plugin, nothing is applied until you choose
*Restart to apply*. Three more failed boots disable the plugin.

## Turn arrows in the cluster and the HUD

The plugin reads the route guidance the iPhone sends to the car (maneuver, distance, street, lanes) and shows it where the BMW
navigation would. The BMW navigation always wins: while it guides, the CarPlay arrows step aside. This works with any app that
sends CarPlay route guidance (Apple Maps, Google Maps and others).

### Through clusterhud (the default)

An install without `--cluster` sends the arrows to [clusterhud](https://github.com/st1ng/clusterhud-service). clusterhud is a
separate service that owns every output to the cluster and the HUD and decides which app is shown where. It draws nothing of its
own, so this plugin still makes the pictures:

- **MOST clusters and HUDs** (MINI HUD, BMW 6WA and 6WB clusters, MINI digital cluster): the plugin sends finished pictures, with
  the street, distance and the *Turn arrows* look options. clusterhud delivers them.
- **Units that draw guidance themselves** (G-series over SOME/IP): only the route data goes (turn, exit, lanes, distance, road),
  and the car draws it.

Every install puts the clusterhud service on the head unit, whatever `--cluster` says, in `/var/opt/hmi/data/rw/clusterhud`.
A newer service already there is kept; an older one is replaced and its settings are left alone. `uninstall` removes the
service only when no other app uses it, and `status` shows its version and its apps.

With clusterhud, *Car and HUD type* and the HUD tuning files (`hud_box`, `hud_inst`, `hud_hide` and the others) are not used:
finding the unit is clusterhud's job. Developer notes: [AGENTS.md](AGENTS.md), "The clusterhud client".

Since 2.0.0-beta.7 CarPlay Advanced sends nothing on MOST itself: every picture and test goes through clusterhud, the one MOST
sender. `--cluster most` and `--cluster both` are gone; an install over one of them moves to clusterhud. `--cluster kombi` (the
Ethernet KOMBI of G-series cars, SOME/IP) stays.

### What the 1.5.x senders did (`--cluster kombi` stays)

| | F-series (MOST cluster: MINI F54/F55/F56, BMW 6WA and 6WB clusters, analog clusters with a HUD) | G-series and J29 (Ethernet KOMBI) |
|---|---|---|
| Who draws | The plugin draws every picture itself, polygon by polygon, on the cluster's `HUDTerminal` over MOST. | The car does: the plugin sends the route to the KOMBI's own guidance service (SOME/IP), and the cluster and HUD draw it. |
| Pictures | Mapbox's maneuver and lane drawings, turned into HUD polygons (previews below). | The car's own arrows, distance and lane row. |
| Status | **Tested in cars**: MINI F54 (HMI 1703) and BMW F30 (ID5 1803 Build 66), among others. | **Not tested in a car.** A port of NBT-AAD's car-verified KOMBI stack, checked against a fake KOMBI only. |

On a MOST cluster the plugin learns the cluster's own handles from the BMW navigation's set-up and asks the cluster how big its
picture area is, so the arrow fits by itself (on the F30's 126 × 77 buffer without any manual setting). On a 6WB with a
windscreen HUD it also draws on the HUD's own terminal. *Car and HUD type* tells it the car instead of guessing. The tuning files
in AGENTS.md are for clusters it cannot read; `sh carplay-advanced.sh hud-probe` shows what a cluster has.

Street names in other scripts get the coding the cluster takes (UTF-16, UTF-8, or Latin letters only, never "?"). When the
iPhone gives no road name, the street line shows the maneuver's description. On the KOMBI the street is shortened to fit the
windscreen HUD, and a highway exit shows its number.

### Arrow style

- **Fill toward the turn**: the arrow fills up with the effect colour as the turn gets closer.
- **Blink near the turn**: the arrow blinks in the effect colour in the last stretch before the turn.
- **Effect colour**: *Automatic* (the colour that stands out best on that cluster, day and night), *Grey* (the cluster's own dim
  tone) or *Black*. What each looks like per cluster: [docs/HUD_COLOURS.md](docs/HUD_COLOURS.md).

The route's start marker never fills or blinks. On units where the car draws guidance itself, these options do not apply.

The pictures as the plugin draws them (white = the way to go, grey = context), built by the plugin's own code from
[Mapbox's drawings](https://github.com/mapbox/mapbox-navigation-ios/tree/v0.40.0/MapboxNavigation) (ISC licence, see NOTICE):

![Maneuver pictures](docs/hud-maneuvers.svg)

![Lane strips](docs/hud-lanes.svg)

## HUD and cluster map (beta)

Since iOS 15.4 an iPhone can draw a second CarPlay screen for the instrument cluster. The plugin asks the iPhone for it and puts
what it draws into the HUD or the cluster. The picture is decoded on the head unit (`libcppip.so`) and delivered through
clusterhud, so this needs the default `--cluster`.

- **Use map or turn card** switches the feature on. Off by default.
- **Show** picks one place:
  - *Map in HUD*: a live CarPlay map in the HUD.
  - *Map in cluster*: the map as the cluster's picture-in-picture on a G30 or Supra cluster.
    On a G-series car with a HUD the car decides where this map goes: in the HUD while the HUD is on, in the cluster when you
    switch the HUD off in the iDrive menu. *Map in HUD* and *Map in cluster* both follow it. *Map in cluster* asks the iPhone
    for the larger picture, which looks sharper in the cluster; *Map in HUD* asks for the HUD's smaller one.
  - *Turn card in HUD*: the iPhone's own turn card (arrow, distance, street), drawn by the iPhone. This is also meant for apps
    such as Waze, which send no route guidance data.
- **Map settings**:
  - *Map size*: the guidance box, or the full HUD. The full HUD works only on older cluster software. On the MINI digital
    cluster it sets the map's height (always full width): Normal ends above the mileage row, Full HUD goes down to the bottom edge.
  - *Map scale*: how big the iPhone draws roads and names.
  - *Map detail*: draws a larger map that the head unit shrinks, for finer lines at more work.
  - *Map colours*: 64, 128 or all colours. More colours look smoother but take longer to send.
  - *Keep map near turns*: the map stays up as a turn gets close. Off, the turn arrow covers it.
  - *Black map background*: the map and turn card always use night colours. Black gives off no light in a HUD.
- **Tester options**: settings for bug reports. Leave them alone unless asked.

Everything here applies after *Restart to apply*. Status: *Map in HUD* ran on a MINI F54 (full HUD 408 × 119, a new picture every
200–400 ms). It is off by default because a few CarPlay sessions dropped while it ran. *Map in cluster* and *Turn card in HUD*
have not run in a car.

## iDrive controller

iDrive 5 HMIs send CarPlay only the knob's rotation and press. These rows add what iDrive 6 has natively, and a bit more:

- **Knob tilts in CarPlay**: up, down, left and right move the CarPlay focus; a held tilt repeats.
- **Turn knob to zoom map**: turning the knob zooms the CarPlay map, through CarPlay's own map-zoom command. *Reverse zoom
  direction* swaps the direction. Not yet tried in a car; the older pinch zoom (Apple Maps only) is a tester option.
- **Touchpad**: the controller's touch surface as CarPlay's own touchpad. One finger scrolls; *Tap to click* selects;
  *Two-finger tap goes back* (two-finger slides also move the focus); *Touchpad sensitivity* Low / Medium / High.

On iDrive 6 the HMI already does the tilts and the touchpad. On some software, though, Connectivity's `carplay.ini` has no
touchpad section and no coding adds one (issue #29). There, *Use touchpad* writes a copy of that file with the section, which the
plugin's boot script puts in place at the next start. Sensitivity is the size the iPhone is told: Low 100 mm, Medium 175,
High 250 (the higher, the further a slide moves).

## Full-screen CarPlay

iDrive 5 gives CarPlay a slot next to a side panel. *Full-screen CarPlay* widens CarPlay's slot in the HMI's layout and tells
the iPhone the larger screen size:

- **MINI**: the iPhone renders 1184 × 480 on the 8.8" screen (tested in a car).
- **BMW, BMW i and Rolls-Royce**: 1440 × 540 on the 10.25", 1280 × 480 on the 8.8". Tested on a BMW F20 (1607) and a BMW F30
  (1803 Build 66); other BMW configurations are untested.

With the full install on a known build, the plugin also forces the HMI's `CARPLAY_FULLSCREEN` flag in memory, so no coding is
needed. Elsewhere it asks the HMI whether the car is coded with `CARPLAY_FULLSCREEN`. If so, the HMI sets that flag itself, and the
plugin only widens the layout and `carplay.ini`, without patching any code. This works with the turn-by-turn install too.

Where the HMI's own layout already fills the screen when coded (iDrive 6), the row stays hidden because there is nothing to
add. Full screen without a known build has been tried in emulation only.

Route data belongs to one CarPlay connection. When its `mm-ipod` ends, a watcher retires only that session's RAM snapshots and
links, including in the full-menu install. Ownership is selected at initialization, before guidance arrives, and active publication
waits for its exit watcher. A late update or watcher cannot remove a newer session's route data. The watcher polls every
10 seconds; the HUD reader and another navigation client's quiet period can add delay. Connected but quiet guidance does not expire.
An initial ownership-claim failure preserves the existing public entry and disables this session's publication until CarPlay reconnects.
The HUD reader retries snapshot lookup and holds its arrow for at most one second while the private session link exists.
RAM snapshots are lost at reboot; boot cleanup retires legacy disk routes only before HMI and mm-ipod start. Publication failures
and recovery are logged without route contents.

## Supported software

Tested in cars:

| Model | HMI build | Verified |
|---|---|---|
| MINI F54, 8.8" | `ID5_1703-490-1650ZD Build 139` | Full-screen CarPlay, iDrive controller, turn arrows on MOST with effects and lanes, map in the HUD |
| BMW F22, 8.8" (6WA, no HUD) | `ID5_1703-490-1650HA Build 79` | Full install with scanned HMI addresses: full-screen CarPlay (the index-named common layout and CarPlay's full-screen state, so no split screen), knob tilts, touchpad; MOST turn-by-turn on the 6WA without a HUD (issue #40) |
| BMW F30 | `ID5_1803-510-1749I Build 66` | Full-screen CarPlay, knob tilts, rotation, touchpad; turn arrows on MOST with day/night effects, fitted automatically |
| BMW F20 | `ID5_1607-490-1610T Build 153` | Full-screen CarPlay on the BMW layout |
| BMW F32 | `ID5_1811-490-1827D Build 34` | Turn arrows, knob tilts |

The full install patches the HMI's code in memory at fixed addresses, so it supports exact software builds, recognised by file
hashes:

| HMI | Build | |
|---|---|---|
| 006_006_006 | ID5_1703-490-1650ZD Build 139 (MINI F54, 8.8") | tested in a car |
| 006_017_006 | ID5_1803-510-1749MA Build 71 | not tried in a car yet |
| NBTevo_ID5_1607_Release | ID5_1607-490-1610T Build 153 (BMW F20) | mapped by a contributor; Full-screen CarPlay **tested in a car**; that build's MINI layout has no CarPlay state to widen |
| NBTevo_ID5_1811_Release | ID5_1811-490-1827D Build 34 (BMW F32) | mapped by a contributor; turn arrows and knob tilts **tested in a car**, Full-screen CarPlay layout checked offline |
| NBTevo_ID5_1703_Release | ID5_1703-490-1650HA Build 79 (BMW F22, NBTevo_K17052I) | the installer's scan of a car's HMI, with which the full install ran in that car (full screen with split screen off, knob tilts, touchpad, HUD directions on the 6WA) |
| NBTevo_ID5_1803_Release | ID5_1803-510-1749I Build 66 (BMW F30) | the installer's scan of a car's HMI, with which the full install ran in that car |
| NBTevo_ID5_1903_Release | ID5_1903-490-1837J Build 41 (BMW F25, F36) | mapped from a car's HMI (`027cf939...`); full install not tried in a car. Another HmiMain3D of this build name (`233ac909...`, issue #27) goes through the scan |
| NBTevo_ID5_1807_Release | ID5_1807-490-1809H Build 29 (BMW F10/F11 retrofit) | Full-screen CarPlay layout checked offline (#59). Full install untested in a car |

On other iDrive 5 software the installer **searches the HMI for the places the plugin uses** (about 20 s on your computer). If it
finds all of them, it asks whether to install with the addresses it found. Untested on that build, but the plugin checks every
word before it changes it, so a wrong address changes nothing. Either way it prints a link to a pre-filled GitHub issue with the
hashes and the addresses, which is all that is needed to add the build. If the search does not find everything, it stops with
nothing changed.

The turn-by-turn install (`--hud`) patches no HMI code and needs no known build. The installer also checks `mm-ipod` (the iPhone
driver the arrows hook into) by hash; an unknown one only gets a note.

> **NBT-AAD.** This plugin has **not been tested together with [NBT-AAD](https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)**
> (Android Auto for the NBT Evo). Both use the same cluster channels and similar hooks, so they may conflict. If you run both,
> please [open an issue](https://github.com/st1ng/nbtevo-carplay-advanced/issues/new) and say how it went.

## Prerequisites

- **SSH access on the head unit.** The NBT Evo's SSH server (root login over ENET, `169.254.199.99`) must be enabled; on most
  units it is not by default. The installer does everything over that connection.
- **For the menu: the car coded with A4A** (apps), so the HMI loads app plugins. CarPlay itself activated and working.
- A **Mac, Linux or Windows computer**, an **ENET cable** (OBD to Ethernet), and the ignition on. On a Mac or Linux the installer
  is the shell script and needs `ssh` (OpenSSH); on Windows it is `carplay-advanced.exe` and needs nothing else (see
  [Install from Windows](#install-from-windows)). macOS and Windows give the cable a link-local `169.254.x.x` address by
  themselves; on Linux set that wired connection's IPv4 method to "Link-Local Only"
  (`nmcli connection modify <name> ipv4.method link-local`).

## Install

From this folder (the installer uploads `plugin/` next to it). The installer logs in over SSH, checks the head unit, shows what it
will do and asks before changing anything:

```bash
sh carplay-advanced.sh install
```

It then:

1. checks the plugin files, and that the head unit answers;
2. reads the HMI. For the full install on iDrive 5 it identifies the software by hash, or searches it (an unknown build where the
   search finds everything asks first; otherwise it stops here, with nothing changed);
3. asks **Proceed?**, copies every file it may replace to `BACKUP/` on your computer *before* it uploads anything, then uploads the
   plugin and backs those files up on the head unit too;
4. installs, prints a summary, and offers to **restart** the head unit.

After the restart: **Media/Radio > CarPlay Advanced Settings**. On a first install every option is off; a reinstall keeps them.

There is one set of plugin files. **`--full`** (the default on iDrive 5) lets the plugin patch the HMI. **`--hud`** (the default on
iDrive 6, where the HMI already has full screen, tilts and the touchpad) installs the same files with a marker that tells the plugin
to patch nothing. The menu then leaves out what needs patching. A `--hud` install switches the turn arrows on and starts the
settings anew, keeping only the turn-arrow and HUD settings of an earlier install; a full install keeps every switch.

Other commands:

```bash
sh carplay-advanced.sh install --dry-run      # every check and the plan, nothing changed
sh carplay-advanced.sh status                 # what is installed, the links, the backups, the clusterhud service
sh carplay-advanced.sh uninstall              # back to the original state (--keep-config keeps your switches)
sh carplay-advanced.sh restart                # restart the head unit
sh carplay-advanced.sh check                  # what decides Full-screen CarPlay on this head unit (hashes, the HMI scan, the
                                              # layouts), read only; writes CHECK-<time>.txt and a pre-filled issue link
sh carplay-advanced.sh hud-probe              # HUD shows nothing? asks the cluster and the HUD what they have (~40 s, changes
                                              # nothing; needs the turn arrows on), then shows test pictures and asks which
                                              # ones you see; saved in BACKUP/ for an issue
```

Options: `--hud` / `--full`, `--cluster chs|kombi` (where the turn arrows go; the default is `chs`, clusterhud), `--yes`
(no questions), `--host user@address`, `--help`.

What changes on the head unit: the plugin folder, the settings folder, the clusterhud folder, and **one line** in the boot script
(removed again by uninstall). Everything else happens while the head unit runs and is gone after a restart once the plugin is
removed.

### Install from Windows

Unpack the release zip and keep `carplay-advanced.exe` in that folder, next to `carplay-advanced.sh` and `plugin/`.

- **Double-click** `carplay-advanced.exe`: it asks what to do (install, install and restart, status, uninstall, restart, check,
  leave safe mode) and keeps the window open at the end.
- Or from a Command Prompt or PowerShell in that folder, with the same actions and options as above:

```bat
carplay-advanced.exe install
carplay-advanced.exe install --dry-run
carplay-advanced.exe status
```

The program runs the same `carplay-advanced.sh` with its own shell, its own SSH client and the few tools the script needs, so a
Windows install does exactly what a Mac install does, with the same questions, backups in `BACKUP/` and summary. It needs no Git
Bash, WSL or OpenSSH. It records the head unit's host key in `%USERPROFILE%\.ssh\known_hosts`, as `ssh` does.

Windows may warn about an unknown publisher (SmartScreen: *More info* > *Run anyway*): the program is not signed. It is built
from `tools/winexe` (`tools/winexe/build.sh`, Go); the source and the build are in this repository.

## How it works

The short version; [AGENTS.md](AGENTS.md) has everything: every hook, address, file format and finding from the car.

- **The menu** is an HMI plugin (`libCarPlayMenu.so`), the same kind the HMI uses for its own apps. When the HMI starts, the plugin
  decides what the car can use. Where it may, it patches the HMI's code in memory (every word is checked first) and hooks the
  controller and touchpad input. It shadows a few system files with path-manager links, which a reboot forgets, and hides the menu
  rows the car cannot use.
- **Full-screen CarPlay** widens CarPlay's slot in the HMI's layout (MINI's own layout, or the common one BMW uses) and tells the
  iPhone the larger screen size.
- **Knob, touchpad and zoom** reach CarPlay as real CarPlay input: `libcppinch.so`, preloaded into the head unit's Connectivity
  process, adds directions to the knob, the touchpad's second finger, and the knob's map zoom.
- **Turn arrows**: `librghook.so`, preloaded into the iPod/CarPlay process (`mm-ipod`), decodes the iPhone's iAP2 route guidance.
  By default it draws the pictures and hands them to clusterhud. With `--cluster kombi` it sends them to the Ethernet KOMBI.
- **The map** comes from CarPlay's alternate screen, which the Connectivity hook asks the iPhone for. `libcppip.so` decodes it in
  software and sends it to clusterhud as pictures.

## Build and test

```bash
CLUSTERHUD_SRC=../clusterhud ./build.sh       # plugin/: the ARMv7 QNX libraries, the menu texts and images
python3 -m unittest discover -s tests         # the tests (macOS / Linux, needs clang; about 10 minutes)
python3 tools/hud_previews.py                 # docs/hud-*.svg, after a change to the pictures
```

Building needs only one pinned upstream LLVM (version in `toolchain.txt`: `clang`, `ld.lld`, `llvm-objdump`, `llvm-nm`; macOS `brew install llvm lld`, Linux a release from github.com/llvm/llvm-project; `LLVM=<prefix>` picks it, the build stops when the version differs) and no BMW files: the libraries link against empty stand-ins that carry only the names of
the head unit's libraries. `plugin/` is committed prebuilt, so installing needs no build. `librghook-chs.so` and the clusterhud
service need a clusterhud checkout (`CLUSTERHUD_SRC`, built there with its `./build.sh`). Without it, `plugin/` keeps the committed
files.

The tests run the real code on the computer: the menu and its rows per car, the layout and `carplay.ini` patches, the HUD
pictures, the iAP2 decoder, the clusterhud client against the service's host build, the KOMBI client against a fake KOMBI, the map
player, and the installer against a simulated head unit.

The menu can be edited as JSON or in a web page: `python3 tools/menu_json.py html` writes `out/menu.html`, which previews every
page with its descriptions and pictures.

| Folder | What |
|---|---|
| `src/` | The plugin and its libraries (C / freestanding C++), the menu texts (`texts.py`, `menu_texts/`) and images |
| `plugin/` | The built plugin: what the installer uploads |
| `tests/` | Unit tests |
| `tools/` | The HUD picture generator (from Mapbox's drawings), the previews, the menu editor, and scripts for the head unit and for car tests (`hud_probe.sh`, `hud_sim.sh`, `altscreen_*.py`) |
| `docs/` | The HUD previews and colour charts |
| `.claude/skills/` | Skills for AI coding agents (below) |

### Skills for AI agents

Much of this project was built with an AI coding agent ([Claude Code](https://claude.com/claude-code)). `AGENTS.md` is written for
such agents as much as for people, and `.claude/skills/` holds two task guides that an agent loads when the task comes up:

- **`hmi-menu`**: adding, moving or removing menu rows. The menu lives in three files that must agree (the XML, the texts and the
  handlers); its `check_menu.py` checks that they do.
- **`hud-glyphs`**: the HUD pictures: regenerating them from Mapbox's drawings, changing the procedural ones (roundabouts, lanes,
  digits), the piece budget, and `preview.py`, which renders any picture to SVG exactly as the head unit builds it.

## Credits

- **[NBT-AAD](https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)** by nanaisu: Android Auto for the NBT Evo. This project stands on
  their reverse engineering: the HMI plugin interface, the MOST/DSI client and the HUD terminal layout, the Ethernet KOMBI
  route-guidance stack, which `src/kombi.h` ports (with their captured route graph, `src/kombitemplate.h`, unchanged), and the G30
  picture-in-picture, which `src/pip*.h` port. Thank you.
- **[NBT-AAD USB Tools](https://github.com/Yalozo/nbt-aad-usb-tools)** by Yalozo: the installer's pre-installation checks follow
  theirs.
- **[Mapbox Navigation SDK for iOS](https://github.com/mapbox/mapbox-navigation-ios)** v0.40.0: the maneuver and lane drawings
  (ISC licence), turned into HUD polygons by `tools/hud_glyphs.py`.
- **[OpenH264](https://github.com/cisco/openh264)** (Cisco, BSD-2-Clause): the decoder of the HUD map, in `third_party/openh264/`.
- [ftojke/BMW-iDrive6-CarPlay-HUD](https://github.com/ftojke/BMW-iDrive6-CarPlay-HUD),
  [JayJay3071/nbt-android-auto](https://github.com/JayJay3071/nbt-android-auto),
  [luka-dev/mib2q-carplay-rgi](https://github.com/luka-dev/mib2q-carplay-rgi) and [f-io/LIVI](https://github.com/f-io/LIVI):
  findings and formats that helped (AGENTS.md, References).
- **Special thanks** to **[Niz93](https://github.com/niz93)**, who tested build after build on a MINI digital cluster, and to
  **[PirouetteFlip](https://github.com/PirouetteFlip)**, whose work on the BMW 6WB cluster and its HUD
  ([bmw-evo-id6-carplay-advanced-6wb](https://github.com/PirouetteFlip/bmw-evo-id6-carplay-advanced-6wb)) taught us how that
  cluster really behaves.
- **Contributors**: [ghackt](https://github.com/ghackt) (the 1.2.x fixes, ported into 1.3.0, and 1.3.1-1.4.6, ported into 1.5.0:
  the iAP2 link fixes, the 6WB detection and windscreen-HUD copies, Car and HUD type, Restart CarPlay, the text encodings, the street
  fallback, the 1903 and 1807 builds, the `check` action and much more), [FreZZZeR](https://github.com/FreZZZeR) (`hud_box` /
  `hud_hide`, PR #13; the F30 Build 66 scan and its docs, PR #20), [Barlows](https://github.com/Barlows) (Full-screen CarPlay on 1607,
  PR #18), [michalkulesza](https://github.com/michalkulesza) (the 1811 build, PR #16), tangshijiao (the 6WB in Chinese: UTF-16
  texts, the menu in Chinese, the 6WB from the set-up), drk9106 (the F06's text fields and the iDrive 6 touchpad, issues #28 / #29),
  nedelcovicileo-gif (the F10 6WB, issue #25), KNKK122 (the 6WB outlines, issue #54), and the owners who tested in their cars and sent
  logs, handle maps and files: cfrogjump (F25), mrmilankd (F31), judirado-byte and jdog-35 (F32), Barlows (F20), itstheodor (F36),
  Sir-Gordon (F06), orionroad, F31-6MT, Zhilongluo, jskmsn-sketch, ONSS12.

## Feedback

Tried it on another car or another software build, found a bug, or run it next to NBT-AAD? Please
[open an issue](https://github.com/st1ng/nbtevo-carplay-advanced/issues/new).

## License

[PolyForm Noncommercial 1.0.0](LICENSE), the installer included: free for personal, hobby, research and educational use, not for
commercial use. The exceptions are Mapbox's drawings (`src/hudglyphs.h` and the previews in `docs/`, ISC), OpenH264's decoder
(`third_party/openh264/`, BSD-2-Clause) and the files from NBT-AAD (PolyForm Noncommercial, with their notice). Details in
[NOTICE](NOTICE).

Not affiliated with BMW, MINI, Apple or Harman. BMW, MINI, iDrive and CarPlay are trademarks of their owners. For educational
purposes only, on your own car and at your own risk (see the disclaimer at the top): it changes how your head unit runs, though
everything it changes can be undone with `uninstall`.
