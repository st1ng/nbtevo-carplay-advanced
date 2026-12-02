# Next car session: HUD video on the unit (software decoder), faster pictures, the cluster map's scale (MINI F54, HMI 1703)

The plan for the next session in the car, in order. Each step says what to run, what to expect and what to record. Run everything from
this branch's worktree (`claude/altscreen-showui`, path `~/Trees/nbtevo-carplay-advanced/altscreen-showui`). Background: `AGENTS.md`
(alternate-screen probe, test channel), `src/hudvideo.h` (header comment), `third_party/openh264/README.md`.

## Where things stand (2026-12-02, end of the session)

- Installed on the car: this branch's build of about 13:00 (probe with showUI and the player restart at keyframes, plugin with the
  `.done` mark and the empty-file wait). Switches: `alt_screen` "248 116 2 1 2 16 1" (cluster map at 248 x 116, showUI on);
  `hud_video` REMOVED (see below). The HUD is on normal navigation.
- Proven in the car on 2026-12-02:
  - **CarPlay's cluster map works:** stream 111 taken + `showUI {uuid, maps:/car/instrumentcluster/map}` + `forceKeyFrame`; the
    iPhone renders at the size we describe (640x480, 408x120, 248x116 seen). Without showUI the iPhone sends a black screen.
  - **HUD:** C05 on junction view 0x13 at x = -158 fills the whole HUD (about 410 x 119 visible); at x = 0 the 248 x 116 box.
    Tf3 (0x10) is drawn over Tf1 (navigation) and Tf2; Tf3's text 0x11 is drawn over the picture (UTF-16 / ISO-8859-15).
    The cluster takes about one call per 100 ms (ack paced); 20 ms bursts overload it.
  - **The KI list** (CA/00) from our client shows in the HUD; the wheel's up/down brings the car's own list back.
  - **HUD video on the unit, hardware decode:** drawn at ~2 s a picture (8 colours, ~7 KB, 18 calls), but the second mm-renderer
    context made CarPlay drop (main stream torn down, reason 248, then the session). Hence the software decoder below.
- Built after the car went offline, not yet run in the car: the player decodes in software (OpenH264, `src/h264sw.cpp`): bit-identical
  to ffmpeg on the car's capture (728 of 728), no picture held back (FlushFrame after each access unit), no renderer or Screen used.

## HUD video: status (2026-12-02, committed on this branch)

- **What it does:** with the switch `hud_video` ("w h colours [x y]", default 248 116 8 0 0) the player (`libcppip.so`) decodes
  CarPlay's cluster stream (stream 111, `alt_screen` on, showUI) in software (OpenH264 v2.4.1, `third_party/openh264`), scales it to
  w x h (nearest neighbour), cuts it to N colours (median cut, no dithering), codes it as F54 C05 (16-bit RLE) and sends one picture at
  a time through the test channel to junction view 0x13 (frame 1 hidden, Tf3 shown; `#pace ack 300`, 438-byte calls). The next picture
  goes only after the plugin's `.done` mark; frames in between are dropped. Stopping puts frame 1 back.
- **Checked in the car:** the drawing path with the HARDWARE decoder (second mm-renderer context): ~2 s a picture (8 colours, ~7 KB,
  18 calls), picture shifted down (bottom cut), and CarPlay dropped (main stream 110 TEARDOWN reason 248, then the session) - never
  without the player. Hence the software decoder.
- **Checked on the computer only:** the software decoder (bit-identical to ffmpeg on the car's capture, no picture held back),
  the whole loop on an x264 clip (`tests/test_hudvideo.py`), `libcppip.so` imports only libc.
- **Open:** the software decoder in the car (no reason-248 drop? CPU?, step 2); speed (~2 s a picture: pacing, tx 1 with ~2 KB
  calls, steps 4.1 and 4.6); the cluster map's scale (dpi, step 3); partial redraw (step 4.4, likely impossible); the sizes from
  ImageGetSize (step 4.5).

## Ground rules

- Never stop `CONN_MOCCA`. Reboot only with the installer's `restart` / "Restart to apply".
- Car data stays in `BACKUP/`; never commit phone names, addresses, VIN, real street names, cluster map pictures.
- If CarPlay drops repeatedly with `hud_video` on: remove `/var/opt/hmi/data/rw/carplaymenu/hud_video` at once and put frame 1 back
  (`ksh /var/hud_probe.sh vis 19 0`, `vis 16 0`, `vis 1 1`; note `vis` takes DECIMAL handles).

## Step 0: before the session (on the computer)

1. **Build the dpi number** (step 3 needs it): `alt_screen`'s optional eighth number = the cluster display's dots an inch, default 200;
   `src/altscreen.h` uses it for `widthPhysical` / `heightPhysical` of the display entry (line ~433) and of the display panel (~563);
   log it in the "probe on" line; a test in `tests/test_altscreen.py`; `AGENTS.md` and `tools/altscreen_car.sh`'s comment.
2. Fix `speedprobe.py`'s log reading (QNX `tail` has no `-n +N`: count lines with `grep -c ''` or read the whole log and cut on the
   computer); move it into `tools/` if it is kept (today's copy: BACKUP/session-20261202 / the session scratchpad).
3. **Bigger calls in the test channel** (step 4.6 needs it): `src/hud.h`'s `kCmdData` 448 -> 2048 (one call up to 2012 bytes: a
   MOST High block, see step 4.6), `tools/hud_c05.py`'s `MAX_SEG` follows it (`--seg` up to 2002), and `src/hudvideo.h`'s batch gets
   a segment size and a `tx` from `hud_video` (optional 6th and 7th numbers; default 438 and 0, as now). The test channel's `tx` line
   and `hud_c05.py --tx` also take **1** (today only 0 / 4; branch `fix-issue46-straight-first-point` already has `hud_tx 1`, commits
   6b09d00 / c610c54: take it from there). A test for each.
4. `./build.sh`; the HUD video tests (`tests/test_hudvideo.py`) and `tests/test_altscreen.py`.

## Step 1: install and check (10 min)

1. `./carplay-advanced.sh status --yes`. If step 0 changed the probe: `sh tools/altscreen_car.sh try "248 116 2 1 2 16 1"` (one reboot).
   If only `libcppip.so` changed: copy it into `/var/opt/hmi/data/rw/Plugins/CarPlayMenu/` (cat > .new, mv), no reboot.
2. Put the probe on the unit again (`/var/hud_probe.sh`), as last time.

## Step 2: HUD video with the software decoder (20 min)

1. `echo "248 116 8" > /var/opt/hmi/data/rw/carplaymenu/hud_video` (on hu-omap). Connect the iPhone (or reconnect CarPlay: the main
   screen's showUI brings a keyframe and the probe starts the player), "CarPlay directions in HUD" on, an Apple Maps route.
2. Watch `/dev/shmem/cppip.log`: `software decoder ready (OpenH264)`, `first picture decoded on the unit, 248 x 116`, `picture N drawn in
   ms`. Expect a picture every ~2 s. Record: is the picture whole (no bottom cut), are colours right, does it follow the route.
3. **The point of this step:** 10+ minutes with no CarPlay drop. Count in `cppinch.log`: `TEARDOWN reason 248` (expect none),
   `SETUP session` (expect one). The player's CPU: `pidin -p cat` (and `hogs -i 1 -n` if present) while driving.
4. `hud_video "408 120 8 -158 0"` with `alt_screen "408 120 ..."` (full HUD) if time allows (needs the reinstall for alt_screen).

## Step 3: the cluster map's scale (dpi) (15 min, needs step 0.1)

The iPhone decides how big labels, lines and the car are from the display's density (pixels / physical mm). With the map on the HUD
(step 2) or the Mac viewer (`clusterlive.py`, BACKUP/session-20261202):
1. `sh tools/altscreen_car.sh try "248 116 2 1 2 16 1 100"`, then `... 200` (as today), then `... 300` (one reboot each; reconnect).
2. Record for each: how much map fits, label size, readability in the HUD. A photo each.
3. Also try a larger picture shrunk by the player: `alt_screen "496 232 2 1 2 16 1"` with `hud_video "248 116 8"` (2x down-scale;
   four times the decoding: watch the player's CPU).

## Step 4: faster pictures (15 min, the Mac; `hud_video` off meanwhile)

The cluster takes ~100 ms a call, 438 picture bytes a call. One fixed map picture (`crop.png`, 37 calls), `speedprobe.py`:
1. Pacing: `ack 300` (reference), `70`, `50`: time to the last answer, answers missing, busy / ErrorAck, does the HUD lag behind.
2. `tx 4` (packet channel, the head unit's batch records) with `ack 300`: if the cluster's cost is per answer cycle, a few records a
   picture could be several times faster; if it is per call, nothing changes.
3. Record the table; the best setting goes into `src/hudvideo.h`'s batch (`#pace`, `tx`). Bigger calls (> 448 bytes) need a plugin
   build: plan it from these numbers.
4. **Redrawing only the changed part** (the player would keep a steady palette, compare each frame with what the HUD shows and send
   only the changed box as one more C05 item, a full redraw with 220 when the box is large or too many items piled up). Three
   questions first, with hand-made pictures (`hud_c05.py show`, no `--clear` for the patches):
   a. **A patch over a picture:** a full 248 x 116 picture at x = 0 (with `--clear --visible`), then a 40 x 20 red box at x = 100,
      y = 40 WITHOUT `--clear`. Does the box sit on top with the picture around it, or does it replace the picture? Then a second
      box at x = 140, y = 60: are both there?
   b. **ImageRemoveItem (21F) on one item:** after a., `raw "21f 0013 <n>"` with n = 0, 1, 2 (and 2-byte forms if refused: the
      ErrorAck names the parameter): which item goes, how are items numbered (in order added?).
   c. **How much piles up:** add 20 x 20 boxes at different places without clearing, 50, 100, 200 of them (a loop of `show`), and
      watch for ErrorAck / busy, items vanishing, slowness, or the HUD resetting. Then one `220 0013` must clear it all.
   **Emulated 6WB says no** (HMIEmu `bmw-6wb.md` 8.7): a second C05 on 0x13 replaces the first with or without 220, and 21F is
   ignored (no case for it). If the F54 does the same, partial redraw is out, and step 4.6 (bigger calls) is the way to speed up.
   Also try the swap for whole pictures without a visible build-up: draw into 0x14 (`--handle 0x14`, 14 hidden), then
   `raw "20e 00130014"` and back. Record what shows and the time of each patch.
5. **The sizes from the cluster itself** (today's were measured by eye: the box at x = 0 ends between 248-255 x 116-119, about
   410 x 119 visible at x = -158; the 512 x 128 texture is the emulator's): ImageGetSize (C04, the F54 form takes the handle only)
   on 0x13, 0x14, 0x10, 0x01, 0x0B and 0x05 (`raw "c04 0013"` etc., answers in the log as `fkt c04 op d`). If 0x13 says 250 x 116
   and something says 512 x 128 or the visible size, the player can take its size and offset from the cluster instead of numbers.
   **Expected from the emulators (HMIEmu, 2026-12-02):** the emulated F54 answers `C04.D 0013 00FA 0074` (250 x 116) to the handle
   alone. The emulated 6WB (`docs/families/bmw-6wb.md` 8.7 in HMIEmu): 0x13 / 0x14 250 x 116, 0x01 / 0x10 252 x 116, 0x0B 146 x 77,
   0x05 126 x 77; the size is NOT a clip (254 x 120 at 0,0 drew whole; only the drawing plane's right / bottom edge clips), negative
   offsets work down to the plane's edge (6WB: x >= -196, y >= -62; beyond it the picture wraps into the wrong memory: do not try
   below -158 / 0 on the car), a second C05 replaces the first (one picture per slot), 21F is ignored there. So check on the car:
   does 254 x 120 at x = 0 show whole (a clip would cut it at 250 / 116)?
6. **C05 over MOST High: one call of ~2 KB instead of 438 bytes (needs step 0.3).** In both emulators (F54 cluster
   `docs/families/mini-f5x-hud.md` 8.7, 6WB `bmw-6wb.md` 8.8 in HMIEmu) a call sent as one MOST High message on a connection of its
   own named after the call (82.00.C05.6, priority 2, frames of 1006 bytes, 2 frames a block) is carried out as one C05: a segment
   carries up to **2002 bytes** of picture (10-byte header + 2002 = 2012). The emulated F54 drew a 248 x 116 picture (5140 bytes)
   as 3 calls in 111 ms of cluster time, against 44 control-channel calls and 2.18 s. One block = one call: a message over several
   blocks is NOT joined (only its first block was drawn), so 2002 bytes is the limit. Answers come on the control channel as now.
   On the head unit that is **DSI transmission type 1**: JayJay's nbt-android-auto sends C05 with type 1 to a 6WB in a car (7 KB in
   360-490 ms). Type 4 is the packetizer's batch (82.00.300), and the 6WB refuses C05 inside a batch (ErrorAck C05 error 03). For the
   HUD video that is ~4 calls a picture instead of 18. On the car:
   a. `tx 1` + one call of 1000 bytes, then 2012 bytes (`hud_c05.py show crop.png ... --seg 2002 --tx 1 --pace ack 300`): answered
      (`fkt c05 op d ... 00 13 00 <k>`)? drawn whole? an ErrorAck (and its error code)? The same 2012 bytes with `tx 0` for comparison
      (the control channel's limit: expect a refusal) and with `tx 4` (expect error 03).
   b. If a. draws: time a full 248 x 116 8-colour picture (~7 KB, 4 calls) and a 408 x 120 one at x = -158 with speedprobe, against
      the 438-byte reference (4.1); then `hud_video "248 116 8 0 0 2002 1"` while driving: pictures a second?
   c. If type 1 is refused or arrives in pieces, record what the log says; the next look is the head unit's own MOST High use.

## Finish

`hud_video` and `alt_screen` as the session decided (or removed with `sh tools/altscreen_car.sh restore`); copy `cppip.log`,
`cppinch.log`, `carplaymenu.log` to `BACKUP/`. Record the results in this file / `docs/in-car-runbook.md`, then commit (no car data).
