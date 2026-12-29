# Addons

An addon is a shared library (`.so`) for the head unit that adds a feature to CarPlay Advanced Settings without being built into it:
a renderer of maneuver pictures, or a process of its own. An addon can be closed source and licensed apart from this project; it talks to
CarPlay Advanced only through the interface below (`src/cpa_addon.h`).

Rules that make addons safe:

- **Nothing of an addon is loaded into the HMI** (HmiMain3D). A *process addon* runs in a process of its own; a *renderer addon* is
  loaded into mm-ipod by `librghook-chs.so` and called for pictures. A broken addon can end its own process or CarPlay's iAP2
  session, never the HMI.
- **Pictures go through clusterhud** (as everything CarPlay Advanced shows): the host hands a process addon the clusterhud client's
  functions; an addon never talks to MOST or the KOMBI itself.
- **The menu is merged at install.** The HMI reads the menu XML and texts once at its start; an addon brings a menu fragment and
  its texts, and the installer app merges them into `CarPlayMenu.xml` and `CarPlayMenu_ALL_Texts.zip` before it uploads them. The
  menu plugin forwards the addon's rows to the addon (files and a command file); it runs no addon code.
- **One interface version** (`CPA_ADDON_ABI`). An addon built for another version is not started (logged).

The [6WB + NBTEVO HUD Plus host example](../examples/f36-hud-plus/README.md) exercises a process addon with simulated telemetry and factory display handoffs. It is outside the normal build and requires a separate telemetry producer for use in a car.

## Files on the head unit

| Path | What |
|---|---|
| `<plugin>/addons/<name>/addon.so` | the addon (`<plugin>` = `/var/opt/hmi/data/rw/Plugins/CarPlayMenu`, `/fs/sda1/opt/hmi/data/ID5/Plugins/CarPlayMenu` at boot) |
| `<plugin>/addons/<name>/addon.ini` | `name=`, `version=`, `abi=`, `kind=`, `slot=`, `start=`, `flag=` (with `start=flag`), `max_restarts=` (written by the installer app from `addon.json`) |
| `<plugin>/addons.tab` | the merged menu's addon rows for the menu plugin, one a line: `<name> <action> <local action> <type> <model> [<group>]`, type `check`, `radio` or `button` (written by the installer app) |
| `/var/opt/hmi/data/rw/carplaymenu/addon/<name>/` | the addon's settings and data: one file a menu row (`a<local action>`, content the value; a checkbox present = on) and whatever the addon keeps (`cpa_host.data_dir`) |
| `/dev/shmem/cpa-<name>.cmd` | menu events for the addon, one a line: `<sequence> <local action> <value>` (appended by the menu plugin, read by the runner) |
| `/dev/shmem/cpa-<name>.log` | the runner's and the addon's log |

## Process addons

The menu plugin starts one runner per installed process addon when the HMI starts (as it starts the map player and the tests):

    CPA_ADDON=<name> LD_PRELOAD=<plugin>/libcpaddon.so /bin/cat

The runner (`libcpaddon.so`, `src/addonrun.cpp`) loads `addons/<name>/addon.so` with `dlopen`, calls its `cpa_addon_entry()`, checks the
interface version, lowers its priority to 10, and calls the addon's `main(host)` with a `struct cpa_host`: logging, the clock, the
addon's settings and menu events, the iPhone's route guidance (as librghook publishes it), whether a CarPlay session runs, the
car's speed where known, and the clusterhud client's functions. When `main` returns the process ends. `host->running()` turns false
when the addon should stop (its folder removed, or the runner asked to stop by `/dev/shmem/cpa-<name>.stop`).

### The runner (`src/addonrun.cpp`)

- Two processes: the first (the supervisor) keeps `/dev/shmem/cpa-<name>.pid` (a second runner of the same addon whose pid file names
  a live process ends at once), lowers its priority to 10, reads `addon.ini`, makes `<settings>/addon/<name>/` and starts the second
  with `fork`, which loads the addon and runs `main`. A `<name>` outside 1 to 24 of a-z 0-9 - makes the runner do nothing.
- **Restarts are the runner's** (not the plugin's): when the child ends with status 0 (`main` returned 0: the addon asked to stop),
  or a stop condition holds, the supervisor ends. Anything else (`main` returned nonzero, a crash, an addon refused: no
  `cpa_addon_entry`, another `abi`, a `name` that is not its folder's, a `dlopen` failure) is restarted while fewer than
  `max_restarts` (0 to 5, default 2; a larger value counts as 5) restarts were made, at least 10 s after the last start, each
  logged ("restart 1 of 2"). The count is per runner: a later HMI start finds the runner alive (or, once it gave up, starts a new one
  with a new count).
- Stop conditions, checked by `host->running()` at most every 500 ms and by the supervisor before every start: `/dev/shmem/cpa-<name>.stop`
  exists (the supervisor deletes a stale one when it starts and the one that stopped it when it ends), `addons/<name>/addon.so` is
  gone, and with `start=flag` the row's file `a<flag>` is gone.
- `menu_poll`: complete lines of the command file with a sequence above the last one seen; at the child's start the file's last
  sequence counts as seen, so events from before the start are not delivered (the settings files hold the state).
- `setting(local, if_unset)`: the file `a<local>`; absent = `if_unset`, empty or not a number = 1, else its number.
- `route`: librghook's record at `/var/iap/pps/routeguidance` (its session alias; rghook.c `RG_PPS`), the `key:n:value` lines hud.h
  reads. No file: 1 with `valid` 0. Lanes: the highlighted angle of each lane, else its first. `distance_text` is the iPhone's
  number and unit ("450 m").
- `carplay`: an mm-ipod process (`cprestart.h`'s /proc scan, at most every 3 s; a known pid is checked at every call).
- `speed_kmh`: `/dev/shmem/carplaymenu-speed`, `CPS1 <CLOCK_MONOTONIC ms, 32 bits> <km/h>`, when less than 5 s old; else -1. Nothing
  in this tree writes that file yet.
- `chs`: the clusterhud client built into `libcpaddon.so` (hidden, its own EABI helpers), handed over as it is.
- Log: `/dev/shmem/cpa-<name>.log`, the runner's lines start with `runner:`; written anew past 64 KB.

### In the menu plugin (`src/cpm.cpp`, `src/addontab.h`)

- At the HMI start the plugin reads `addons.tab` (at most 16 KB, 256 rows, 10 addons; a larger file is not read). A line that does
  not fit (a name outside a-z 0-9 -, an action outside 10000..19999 or not `10000 + 1000 k + local`, rows of one addon in two slots,
  a check or radio model outside 10000..19999, an action given twice, another type) is logged and skipped. Each row gets one handler
  (the same stub, the row as its object); after the base `onInit` each checkbox and radio model is set from its file.
- A checkbox toggles its model and writes `a<local>` (`1`) or deletes it; a radio button sets its group's models and keeps only its
  own file; a button only forwards. Every use appends `<sequence> <local> <value>` to `/dev/shmem/cpa-<name>.cmd` (checkbox 0 / 1,
  radio and button 1); the sequence goes on from the file's last one. The file is bounded: past 4 KB it is written anew with its
  last complete lines (at most 1 KB) and the new one.
- Process addons (`addon.ini` `kind=process` or `both`, `addon.so` there): `start=boot` (or no `start`) are started at the HMI
  start; `start=flag` with `flag=<local>` only while that row's file is there, and when the row is switched on (a runner already
  alive ends the second at once). `start=flag` without a valid `flag` is not started (logged). Each start is
  `spawnle(P_NOWAITO, "/bin/cat", ...)` with `CPA_ADDON=<name>` and `LD_PRELOAD=/fs/sda1/.../CarPlayMenu/libcpaddon.so`, logged in
  `/dev/shmem/carplaymenu.log`. In safe mode (the bootloop guard) no runner is started; the rows still save and forward.

### In the installer script (`carplay-advanced.sh`)

- A payload (`plugin/` on the computer, `--payload` on the head unit, the update's `$STAGE/CarPlayMenu/`) may hold `addons/` and
  `addons.tab`. Checked before anything is sent or changed: folders named 1 to 24 of a-z 0-9 -, at most 10, each with exactly
  `addon.so` (an ARM ELF shared library) and `addon.ini`, plain files and folders only, `addons.tab` only with `addons/`. Anything
  else stops the run with nothing installed.
- From a computer they are uploaded with the plugin's files, each read back and compared.
- On the head unit they are staged into the new plugin folder (`addons/<name>/`, `addons.tab`; an empty `addons.tab` is left
  out) and switched in with it, so the backup and the rollback hold them as every plugin file. An install or update without
  `addons/` leaves no addon: the old folder goes into the backup with the old plugin. After the commit, the runner of every addon of
  the replaced plugin is asked to stop (`/dev/shmem/cpa-<name>.stop`); the next HMI start starts the new ones.
- `carplaymenu/addon/` (the settings and data) stays like the switches: in the full install's settings copy of the backup, and
  copied into the new settings folder by a turn-by-turn (`--hud`) install. The plan says so.

## Renderer addons

A renderer addon draws the maneuver picture of a turn-arrow style in mm-ipod, for every picture, through
`struct cpa_junction` in `cpa_addon.h`. `librghook-chs.so` looks for renderer addons once per session
(`addons/*/addon.ini` with `kind=renderer` or `both`), loads them with `dlopen` and asks each `has_kind` before it draws a style that
wants one. No renderer: the style falls back to its polygons.

The loader is `rga_junction()` (`src/rgaddon.c`, in `librghook-chs.so`): it looks at the first plugin folder that has `addons/` once
per process and returns the first renderer addon whose `abi` is `CPA_ADDON_ABI` and whose `junction` has version 3 and all three
functions, else 0; every step goes to `rghook.log`. A refused library stays loaded but is never called. Nothing in this tree calls it
yet.

## The menu fragment

An addon package (below) holds `menu.xml`: the same three sections as `CarPlayMenu.xml`, with the addon's own numbers.

```xml
<addonMenu entryState="20" entryBefore="restart">
  <actions> ... raAction / hmiAction ... </actions>
  <models> ... raBoolModel / textIdModel / raPreviewModel ... </models>
  <hmiStates> ... the addon's pages ... </hmiStates>
  <entry> one component: the row that opens the addon's first page (or a checkbox) </entry>
</addonMenu>
```

- Numbers inside the fragment (component, action, model and state ids, `target`, `previewState`, `textId`) are local: 1 to 999.
  The installer app gives each installed addon a slot k (0 to 9) and adds `10000 + 1000 k` to every one of them; the plugin's own
  numbers stay below 10000.
- `entryState` is the page the entry row goes into (20, the main page, by default), placed before the component named by
  `entryBefore` (`restart` = *Restart CarPlay*) or at the end.
- Rows the addon handles: every `raAction` of the fragment. Its `type` comes from the component that uses it: `checkbox` (the plugin
  toggles its `raBoolModel`), `radiobutton` (one of a group: the plugin sets the group's models; the group is the state the buttons
  share), `button` (an event only). `hmiAction`s (opening a page) are the HMI's own and are not forwarded.
- Texts: `texts/<language>.txt` in the HMI's files (`de.txt`, `en-UK.txt`, ...: `<local text id>=<text>`); a language the addon lacks
  gets its English (`en-UK.txt`, else `en-US.txt`).

## The package

A zip with `addon.json`, `addon.so`, `menu.xml` and `texts/`, and, to be installed without a question, a signature
`<zip>.sig.json` (the format of [UPDATE_PROTOCOL.md](UPDATE_PROTOCOL.md), `file` the zip's name, `tag` the addon's `name@version`).

```json
{ "format": 1, "name": "example", "version": "1.0.0", "abi": 1, "kind": "process", "title": "Example",
  "start": "flag", "flag": 3, "max_restarts": 2, "min_release": "2.0.0-beta.17", "license": "..." }
```

- `name`: 1 to 24 of `a-z 0-9 -`.
- `kind`: `process`, `renderer` or `both`. `addon.so` must be a 32-bit ARM ELF file.
- `start`: `boot` (the default: from the HMI's start) or `flag` (only while the checkbox with local action `flag` of its own menu is
  on; the app checks that it is one).
- `max_restarts`: 0 to 5 (default 2): how often a runner that ended without the addon asking (a nonzero return of `main`, a crash) is
  started again, per HMI start.

### Signatures

`<zip>.sig.json` is a release signature (UPDATE_PROTOCOL.md) with the tag `name@version`. Two keys are accepted
(built into the installer app, each with its `role`):

| Role | Signs |
|---|---|
| `release` | the owner's key: releases and the project's own addons |
| `addons` | the third-party key: other authors' addons, signed through the portal after review. Never accepted for a release. |

The app shows which of the two signed an addon. A package without a signature is installed only after the user agrees (for
developers); one whose signature does not verify is refused. Nothing limits what an addon's code may call on the head unit (it runs as
root, like everything there): the signature is the control, and clusterhud shares the displays out.

## In the installer app

- *Add an addon…* reads a package (and `<zip>.sig.json` next to it) and checks its signature (above). The packages chosen are
  kept in the app's data folder (`addons/<name>.zip`) and go with every install and update: the app merges them into a copy of the
  release (`withAddons`: merged `CarPlayMenu.xml` and texts zip, `addons.tab`, `addons/<name>/addon.so` and `addon.ini`), so an update
  keeps them, and an addon removed from the list leaves the head unit with the next install or update.
- Slots follow the list's order (by name); an addon's numbers move when one before it is removed, which is harmless: its settings are
  kept by local number.
- A release whose installer does not mention `addons.tab` cannot carry addons: the app says so instead of installing.
- The probe lists the installed addons (`addons/*/addon.ini`); the window warns about one on the head unit that is not in the list.

## Interface versions

| `CPA_ADDON_ABI` | Changes |
|---|---|
| 1 | first: process addons (`struct cpa_host`, with `start` and `max_restarts`), renderer addons (`struct cpa_junction`, request version 3) |
