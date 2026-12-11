# Next car session: HUD video on the unit (software decoder), faster pictures, the cluster map's scale (MINI F54, HMI 1703)

The plan for the next session in the car, in order. Each step says what to run, what to expect and what to record. Run everything from
the combined worktree **`car-session-next`** (path `~/Trees/nbtevo-carplay-advanced/car-session`: `clusterhud-client` 7d5c151 merged
with `claude/altscreen-showui` e9d0c60, step 0 built there; `plugin/` is that build). Background: `AGENTS.md` (alternate-screen probe,
test channel), `src/hudvideo.h` (header comment), `third_party/openh264/README.md`. **The commands in order: "Run sheet" below.**

**Order (the user's decision, 2026-12-03): the clusterhud service FIRST** (section "First: clusterhud on the F54" after step 0),
then every other step with clusterhud as the sender, not the app's own drawing. Where a step needs something clusterhud lacks, the
table in that section says so: such a step is listed and decided on in the car, never run on the own drawing by silent fall-back.

## Next: factory take-over through the HMI plugin (clusterhud 0.4.0) - NOT RUN YET

Item 6 of 2026-12-09 failed because the service never sees BMW's own HUD traffic over DSI. Since clusterhud 0.4.0 the HMI plugin
forwards it (`src/hudseen.h`, clusterhud `docs/PROTOCOL.md` "Factory signs"). Build: branch `clusterhud-client` (plugin/ holds the
build with clusterhud 0.4.0; merge it into `car-session-next` for the combined build). The installer replaces the 0.3.0 service (newer
version). Keep the 2026-12-09 prefs (`log` 2, `keep`, `most_tx` 1); `urgent_off_carplay` / `near_off_carplay` do not matter here.

| # | what | expect / record |
|---|---|---|
| F1 | install; iPhone, Apple Maps route, CarPlay guidance on the HUD | `/dev/shmem/carplaymenu.log`: "cluster 'chs': other clients' HUD calls ... go to clusterhud as factory signs", then "first factory signs sent to clusterhud" once the service draws (its own calls come back); `/dev/shmem/clusterhud.log`: "MOST messages from another process (SEEN)" and NO "other client on 82/00" line while only CarPlay draws (the service recognised its own calls). An "other client" line here = the hash does not match: record it, it holds the first data bytes |
| F2 | start BMW route guidance (the iPhone ends its own) | clusterhud.log: "other client on 82/00: 0101 -> 201f fkt ... op 13 ...: 4 picture calls in 3 s, the BMW navigation draws" (the cluster's answers to the navigation's client: all the HMI sees of it; the device may not be 201f on the F54: record it), "BMW's own output holds the display" within ~1 s; the HUD shows BMW's arrow alone, ours never over it. `python3 tools/car_session.py snap factory` |
| F3 | let BMW guide 1-2 min, a turn or two | the display stays BMW's (no "ended" while it draws; if it does end mid-route, note the gap: BMW redraws less than once every 5 s?) |
| F4 | stop BMW guidance; start the CarPlay route again | clusterhud.log "BMW's own output ended" about 5 s after BMW's last call, then our picture is drawn again (no service restart needed). This was the FAIL of 2026-12-09 |
| F5 | a check-control warning or speed camera over our picture (if one comes) | "another client drew over our picture (a warning?)", then "the other client is done" 4 s after it: our picture back |
| F6 | HUDSelection: anything in clusterhud.log "HUDSelection ..." (first seen / changes) | now comes from the HMI's view (was 7c78 when asked by the service); record each value and what the HUD showed |
| F7 | rate: carplaymenu.log once a minute "factory signs to clusterhud: N datagrams, N messages, N left out" | "left out" should stay 0 or small; a large number = the 8-a-datagram / 50 ms limit is too tight for this unit |

If F2 fails: `debug_log` on (or the menu's HUD debug log), `carplaymenu.log` "HUD seen" lines show what the HMI saw while BMW
guided: which device the answers go to, which functions (21D / 220 / 20E = picture calls; only 204 / 210 = no burst, then only the
cover rule holds our picture back). No "HUD seen" line at all while BMW guides = the HMI does not see the navigation's traffic on
this unit: record it, the design needs another source. Fallback in the car: `python3 tools/car_session.py term` restarts the
service, as on 2026-12-09.

## Next: CarPlay drops (reason 248), then hardware against software decoding - NOT RUN YET

Why: on 2026-12-02 the HUD video drew from a hardware decode (`pipdecoder.h`, a second mm-renderer context, NBT-AAD's way: see
AGENTS.md "G30 picture-in-picture", decoder) and CarPlay dropped with reason 248, so the player went to OpenH264. On 2026-12-09
reason-248 drops came again with the software decoder: the hardware context may not have been the cause. NBT-AAD runs the same
two-context set-up in cars, but only next to Android Auto's own video, never next to the factory CarPlay's. Part A finds what
causes the drops; part B compares the two decoders. Notes go to `BACKUP/session-<date>/decoder.md`.

**Built (2026-12-11, not run in a car):** the test switch `hud_video_hw` (any content; read when the player starts, so a
reconnect applies it). On: the HUD video decodes with `pipdecoder.h` (a second renderer context `kombi_hw_<pid>`, read back at the
`hud_video` size, at most 15 a second); off: OpenH264 as before. `/dev/shmem/cppip.log` says which ("hud_video_hw on" / "the
software decoder"), then "hardware decoder ready ..." or the failing stage ("pip: decoder: ..."); any failure of the hardware path
closes it ("hardware decoder closed: the software decoder (OpenH264) goes on") and asks for a keyframe. On hu-omap:
`echo 1 > /var/opt/hmi/data/rw/carplaymenu/hud_video_hw` (on), `rm` it (off). Host tests: `tests/test_hudvideo.py`
(test_hardware_decoder_*).

**How to count a drop:** on hu-omap `grep -c 'TEARDOWN reason' /dev/shmem/cppinch.log` (then `grep 'TEARDOWN reason'` for the
reasons) before and after each run; `python3 tools/car_session.py mmipod` (a new pid = a new CarPlay session).
**One screen cycle:** CarPlay on the screen, Apple Maps route, MENU, wait 5 s, back to CarPlay, wait 10 s. Five cycles a run.

| # | set-up (reconnect the iPhone after each change; Restart to apply where it says) | record |
|---|---|---|
| A1 | `hud_video` off (renamed `hud_video.off`), `alt_screen` on as left (the iPhone still sends stream 111, no player) | drops in 5 cycles |
| A2 | `alt_screen` off too (renamed; Restart to apply): the stock receiver, no stream 111 | drops in 5 cycles. A drop here = not ours at all |
| A3 | `alt_screen` back (Restart to apply), `hud_video` on, software decoder (sender 1, clusterhud) | drops in 5 cycles; the player's CPU (`pidin -p <pid> times`, twice a minute apart) |
| A4 | as A3, ten minutes of driving with the route | drops, and what happened just before each (screen change, BMW guidance, nothing) |
| B1 | as A3 plus `hud_video_hw` (needs the switch above) | `/dev/shmem/cppip.log`: decoder ready, the window found, its geometry, read-back times; drops in 5 cycles |
| B2 | as B1, ten minutes of driving | drops; pictures a second to the HUD against A4; the player's CPU; a photo of the HUD each; the main CarPlay screen smooth while the cluster map moves? |
| B3 | disconnect the iPhone | `ls /pps/services/multimedia/renderer/context/`: no `kombi_hw_<pid>` left; the next connection's main screen fine |

Reading it: drops in A1 or A2 = the receiver or the probe, not a decoder (then B is worth running); drops only in A3 / A4 = the HUD
video's side (the player, the service's MOST traffic): run B1 once and stop at its first drop. B1 / B2 without drops and with more
pictures or less CPU than A3 / A4 = the hardware decoder can come back, as an option first. At any run that drops again and again:
`hud_video_hw` and `hud_video` off, reconnect. Never stop `CONN_MOCCA`.

## Results of the session of 2026-12-09 (MINI F54, HMI 1703)

Notes as taken: `BACKUP/session-20261209/notes.md` (car data, not committed). Fixes made in the car and after it are on this
branch and in clusterhud 0.2.0.

**State left in the car:** this build with clusterhud as sender, `hud_video.off` (HUD video switched OFF for the screen-switch
test, rename it back to `hud_video` to use it), `alt_screen` "408 120 2 1 2 16 1 300 10", `alt_screen_url` = URL 9 below,
clusterhud prefs `keep`, `log` 2, `most_tx` 1, `bmp_seg` 32000, `bmp_colours` 1, `urgent_off_carplay`, `near_off_carplay`.

**clusterhud's 11 items** (sent to the clusterhud session):

| # | result |
|---|---|
| 1 start | FAIL as shipped, fixed: spawned with PATH only, the MOST back end could not load `libsys_dsi_colibry.gpp.so.8`'s dependencies (`/opt/sys/lib`); the client now passes LD_LIBRARY_PATH and the DSI variables. Sockets, signal, vsnprintf, `/dev/shmem`: fine |
| 2 detection | PASS: mini-f5x-hud measured, buffer 120 x 72, arrow box (35,15) 50 x 50, 3 text roles |
| 3 type 4 | refused ("answered only with errors"), fall-back to 0 kept, 96 points. Type 1 forced: guidance refresh 480 ms (type 0: 1200 ms). MOST switches are read only at service start |
| 4 picture | PASS: same as 1.5.3 by eye |
| 5 effects | not checked one by one (menu looks); palette index 0 = transparent (01000000) |
| 6 factory | FAIL: no factory sign reaches the service over DSI; BMW's arrow drew over ours, then the HUD stayed blank until a service restart. The iPhone ends its own route when BMW guidance starts. HUDSelection (asked by the service) stays 7c78. The HMI process sees all HUD traffic ("HUD seen 0101>205a"): the place for factory signs |
| 7 stop / kill | SIGTERM: PASS (1 s, pid file removed, client back in ~3 s). kill -9: new service in 2.5-3 s, guidance back; once CarPlay dropped 12 s later (cause unknown), once not |
| 8 installer | home with `version`, `users/carplay`; `/proc/<pid>/exefile` is EMPTY (stopped by the pid file anyway); `--cluster most` brings the 1.5.3 sender back; uninstall as last user removes the home. A service with an unchanged version is not replaced (hence 0.2.0) |
| 9 mm-ipod | OPEN: CarPlay dropped several times (after BMW guidance started, after a kill -9, and with reason 248, see below) |
| 10 text | not reached (needs a long street name while driving) |
| 11 bitmaps | PASS: chs_bitmap draws whole (248 x 116 and 408 x 119 extended); HUD video through the service |

**C05 over MOST High (type 1):** the F54 JOINS blocks: one C05 of ~20 KB drew whole (both emulators draw only the first 2002
bytes). 248 x 116 bands (~7 KB): 438-byte calls 17 calls / 1.8 s, 2002: 7 / 0.9 s, 3000: 6 / 0.7 s, one call: 5 / 0.7 s; the
408 x 119 checker (~20 KB): 2002: 2.6 s, one call 1.9 s. A first picture of a claim costs 4 extra calls; later pictures (C05 + one
call) 200-400 ms at full width whatever the colour count. Gauges: ~190-350 ms a picture, 3-5 fps (the service drops pictures that
come while busy).

**HUD video through clusterhud (sender 1):** works; full HUD 408 x 119 at -158; colours 8 -> 16 -> 32 -> 64 -> 128 -> no cut, each
looked better at about the same time a picture; kept palette needs ~40 % (10 %: text switched green / grey every second). The
player asks for keyframes after decode errors (OpenH264 gives nothing until the next one): errors are frequent, cause unknown.
`maxFPS` 10 works (stream ~8-10 fps); `mapAppearanceMode` 1 / 2 changed nothing. dpi: 100 more map; 300 bigger and preferred;
800 = 300 (the iPhone caps it). Full-width map during guidance: rule 9 kept CarPlay's near turn (HIGH) -> picture held to the
250 box and refused; `near_off_carplay` (new) lets the map win.

**Cluster URLs at 248 x 116 (parked):** `/map` never shows the card (showETA=yes adds the ETA); the root shows the card alone
unless maneuverLayout is left / right (then map + card; lower case works); card-only URLs send nothing while the card does not
change; `nowplaying://` ignored; `maps:/` ended in a session drop (reason 248); `nextGenHostedContent:` 18-20 map + card, 21 froze
the HUD video. The car sat right of centre with `/map` during guidance; URL 9 (`/map?showETA=no&maneuverLayout=topAligned&showSpeedLimit=no`)
centres it.

**CarPlay drops, reason 248:** the main screen 110 set up again after the screen came back from the car (`modesChanged`) hangs
6.5 s and ends with TEARDOWN reason 248; the session falls and the next tries too. Seen after URL 4 and while driving (three drops
in 25 s, ~2 min in), both with the HUD video on; CPU is not it (player ~1.5 %). **Next:** the A/B test (screen away and back
five times with `hud_video` off, then on) - set up, not run.

**Unit facts:** no `touch`, `tr`, `head`, `env`, `cksum` on hu-omap; `grep -c ''` fails (use `grep -c '^'`); the ENET link drops
now and then (the unit keeps running); the probe's log had a 4000-line budget eaten by CONTROL iAPSendMessage in 4 minutes
(now sampled).

**Open for next time:** the 248 A/B test; item 10 (long street names) and item 5 (menu looks) while driving; mid-drive blanks
(`hud_sel_poll` 1 and watch the log); factory signs from the HMI process; the decode errors' cause; ask for a keyframe only after
2 s without a picture; installer: copy backups to the computer only on request, keep 2-3 on the unit, bring settings back after
an uninstall.

## Run sheet (prepared 2026-12-03; every command from `~/Trees/nbtevo-carplay-advanced/car-session`)

Car data lands in `BACKUP/session-<date>/` (gitignored). `tools/car_session.py` (no arguments: its help) does the clusterhud and URL
steps; `tools/speedprobe.py` the timings of step 4; `tools/altscreen_car.sh` the install with the probe's switches.

| # | what | command |
|---|---|---|
| 0 | the unit reachable, today's state | `./carplay-advanced.sh status --yes` |
| 1 | install the combined build (clusterhud = sender), probe on with the cluster map 248 x 116, URL live; one reboot | `CPA_ALT_LIVE=1 sh tools/altscreen_car.sh try "248 116 2 1 2 16 1"` |
| 2 | clusterhud prefs; first look (before the iPhone) | `python3 tools/car_session.py prefs log=2 keep=1` then `python3 tools/car_session.py snap installed` |
| 3 | connect the iPhone, Apple Maps route, "CarPlay directions in HUD" on; the service started? | `python3 tools/car_session.py snap started` (pid, exefile, pidin mem, home, prefs, kept state, state text, log) |
| 3a | the service's own view (items 2, 11): caps, area info, palette, bitmap probe | `python3 tools/car_session.py caps` (clusterhud's chs_tool, run from /dev/shmem; nothing installed) |
| 4 | guidance through clusterhud (First 4, items 4 / 5 / 10); photos | `python3 tools/car_session.py log 60`; menu: Fill, Blink, colours, comma, street, mono, convex |
| 5 | transmission types (First 5, item 3) | `python3 tools/car_session.py tx 4` / `tx 0` / `tx 1` / `tx auto`, reconnect between, `snap tx4` etc. |
| 6 | factory take-over (First 6) | BMW route guidance on and off; `python3 tools/car_session.py snap factory` |
| 7 | stop / kill (First 7, item 7) | `python3 tools/car_session.py term`, then `python3 tools/car_session.py kill9` |
| 8 | mm-ipod alive all session (item 9) | `python3 tools/car_session.py mmipod` now and then (a new pid = a reset) |
| 9 | HUD video (step 2) THROUGH CLUSTERHUD (the order rule): the player sends chs_bitmap (app id carplay-video, HUD map area) | on hu-omap `echo "248 116 8 0 0 438 0 1" > /var/opt/hmi/data/rw/carplaymenu/hud_video`, reconnect; `/dev/shmem/cppip.log` ("to clusterhud", refusals with their limit) and `car_session.py log`; full HUD: `"408 119 8 -158 0 438 0 1"` (the service's extended box is 410 x 119: 120 rows are refused). Does the video push the guidance off (extended covers GUIDANCE)? Then the test channel for comparison: `"248 116 8"` (sender 0) |
| 9a | bitmaps through the service (items 3 / 11, steps 4.2 / 4.6), `hud_video` off | `python3 tools/car_session.py bitmap bands`, `bitmap checker 408x119 -158,0`, a PNG; each with `tx 4` / `tx 0` / `tx 1` (reconnect between): the log's times per picture |
| 9b | gauge fps through the service (small pictures: does a one-call picture reach about 10 fps?), `hud_video` off; sizes and pictures in `docs/img/gauges.png` (`python3 tools/hud_gauge.py sizes -o docs/img`) | `python3 tools/car_session.py fps combo-lean 248x56`, `fps rpm-solid 248x16`, `fps speed 80x40`, then two-call ones: `fps rpm-bar 248x28`, `fps combo 248x116`; each with `tx 1` and `tx 4` / `tx 0` (reconnect between): fps and refusals per run. Without the service for comparison (test channel): `python3 tools/hud_gauge.py fps combo-lean --tx 1 --seg 2002 --out BACKUP/session-<date>/fps.log`, then `--tx 0 --seg 438` |
| 10 | dpi (step 3), one reboot each | `CPA_ALT_LIVE=1 sh tools/altscreen_car.sh try "248 116 2 1 2 16 1 100"` (then 200, 300) |
| 11 | timings (step 4.1 / 4.2 / 4.6a), `hud_video` off; the HUD shows each picture | `python3 tools/speedprobe.py <picture> --table --out BACKUP/session-<date>/speed.log` (picture: `BACKUP/session-20261202/crop.png` from the altscreen-pip-stub worktree, or any PNG) |
| 12 | 4.6b if type 1 draws: the HUD video with 2 KB calls | `echo "248 116 8 0 0 2002 1" > .../carplaymenu/hud_video`, reconnect |
| 13 | cluster scene URLs (step 5): offers first, then 1..30 | `python3 tools/car_session.py offers`; `python3 tools/car_session.py url next` (repeat; `url list`, `url <nr>`), a photo each under the name it prints |
| 14 | installer checks (item 8), last | `./carplay-advanced.sh install --cluster most --yes` (old sender back?), `./carplay-advanced.sh uninstall --yes` (home removed?), then step 1 again or what stays in the car |
| 15 | copy everything; the clusterhud report | `python3 tools/car_session.py fetch`, `python3 tools/car_session.py report` -> `BACKUP/session-<date>/clusterhud-report.md`: fill in, check for street names, send to the clusterhud session |

Built for this (2026-12-03, on `car-session-next`, not run in a car):
- `alt_screen`'s eighth number = dpi (default 200), logged in the "probe on" line (`, 200 dpi`).
- `alt_screen_url_live` (switch file): after the first showUI the probe reads `alt_screen_url` every second while the session is up;
  a new URL: `showUI: alt_screen_url changed: <url>`, showUI + forceKeyFrame, then `showUI <url>: +2 s .. +10 s: <frames> frames
  (<k> keyframes), <bytes> bytes a second`. The iPhone's offers (`altScreenURLs`) and `suggestUI` were logged before already.
- Test channel: calls up to 2048 bytes (`kCmdData`; longer calls built in one static buffer, short ones on the stack as before),
  `tx 1` (one MOST High message a call); `hud_c05.py --seg` up to 2002, `--tx 0|1|4`; `hud_video`'s 6th / 7th numbers (seg, tx).
- `tools/speedprobe.py` (the 2026-12-02 copy fixed: the log's line count with `grep -c ''`, no `tail -n +N`), `--table` runs 4.1,
  4.2 and 4.6a in a row.
- `tools/car_session.py` (above); `altscreen_car.sh try` keeps the installer's sender (clusterhud) instead of forcing `--cluster most`
  (`CPA_CLUSTER=most` for the old one), `CPA_ALT_LIVE=1` writes `alt_screen_url_live`.
- `hud_video`'s 8th number = sender: 1 sends each picture to clusterhud (`chs_bitmap`, app id `carplay-video`, the HUD's map area,
  the extended box when x < 0; dropped while the service is busy); `libcppip.so` has the clusterhud client compiled in.
- clusterhud branch `car-tools` (worktree `~/Trees/clusterhud-car`, from main b886949): `tools/target/chs_tool.c` ->
  `plugin/libchs-tool.so`, a preload tool for the unit (`caps`, `bitmap`); `car_session.py caps` / `bitmap` copy it to /dev/shmem
  and run it. Checked on the computer against the service with its null back end (mini-f5x-hud): caps as the profile says,
  248 x 116 pictures taken, 408 x 120 extended refused (height limit 119).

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

## Step 0: before the session (on the computer) - DONE 2026-12-03 on `car-session-next` (see the run sheet)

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
4. **Cluster URLs live** (step 5 needs it): today `alt_screen_url` is read once (Connectivity's first call) and showUI goes only after
   the streams' SETUP, so each URL would cost a reboot. Build: while stream 111 is up, the probe looks at `alt_screen_url` every second
   and on a change sends showUI with the new URL + forceKeyFrame (same thread rules as now: never from the SETUP hook or a completion);
   log `showUI <url>: <result>` and the frame rate / bytes a second of stream 111 for 10 s after it. Also log the iPhone's offer list
   (`altScreenURLs` in its GetInfo request, the property names are logged already) and any `suggestUI` command with its `urls`
   (answered as now). `g_as_url` 160 bytes: enough for the longest URL below (~110). A test in `tests/test_altscreen.py`.
5. `./build.sh`; the HUD video tests (`tests/test_hudvideo.py`) and `tests/test_altscreen.py`.
6. **clusterhud build for the car** (the first step needs it): `~/Work/clusterhud` (main at b886949, not pushed)
   `./build.sh` -> `libclusterhud-svc.so`; the CarPlay side is worktree `~/Trees/nbtevo-carplay-advanced/clusterhud-client` (branch
   `clusterhud-client` at 7d5c151, cut from 1.5.3, not pushed: `librghook-chs.so`; its `plugin/` holds the service built from b886949). Its installer: every `install` (full and `--hud`)
   puts the service into `/var/opt/hmi/data/rw/clusterhud` on hu-omap (`libclusterhud-svc.so`, `version`, `prefs/`, `users/carplay`);
   a plain install makes clusterhud the sender (writes `chs` to `carplaymenu/cluster`, and `hud.h` `kombiOnly()` keeps the plugin's own
   MOST drawing quiet); `--cluster most|kombi|both` bring the 1.5.3 senders back. Before the session:
   - **One build with both:** this branch (`claude/altscreen-showui`: alt-screen probe, showUI, HUD video player) and `clusterhud-client`
     are separate branches cut from different points; the steps below need the probe AND the clusterhud sender in the car. Merge
     (or rebase one on the other) into one test branch, build, run both branches' related tests.
   - Read `./build.sh`'s list of unverified QNX assumptions in clusterhud (vsnprintf import, SOCK_DGRAM value, bind / recvfrom /
     sendto / getsockname from libsocket.so.3, SIGPIPE): a start failure in the car most likely comes from one of them.
   - The tools `chs_caps`, `most_trace`, `chs_clear` are built for the computer only so far (`build.sh` makes `out/target/{svc,client}`):
     in the car read the capabilities from `/dev/shmem/clusterhud-state` (text part after the struct: `cat` / `strings`) and the
     log from `/dev/shmem/clusterhud.log` (pref `log` 2). If a car-side `chs_caps` is wanted, build it for the target first.
   - **For step 2 through clusterhud** (see the table): the player needs a clusterhud client: decode as now (OpenH264) and send
     `chs_video` with `CHS_CODEC_RAW_BGRA` (the service has no decoder: `src/render/h264_stub.c`) or `chs_bitmap` ARGB8888 frames to
     `CHS_AREA_MAP` on the HUD, dropping on `CHS_E_BUSY`. Built 2026-12-03: `hud_video` sender 1 (chs_bitmap; see the run sheet).

## First: clusterhud on the F54 (30 min, needs step 0.6)

**Content model (clusterhud b886949 / client 7d5c151, 2026-12-03):** the service no longer draws on MOST units. On the F54 the
CarPlay hook builds the 1.5.x picture itself (same shapes; polygon-for-polygon parity tested on the host) and sends it with
`chs_draw`; the service only fits and sends it. The menu's look options work from `carplaymenu/` as in 1.5.3 (fill, blink,
`hud_colour` / `hud_colour_day`, comma, street, mono, convex): nothing to set by hand in clusterhud's prefs, where `hud_fill` /
`hud_blink` / `hud_colour` no longer exist. clusterhud's own MOST keys are only `hud_hide`, `hud_text_handles`, `hud_text_enc`,
`hud_comma`, `hud_points`, `most_tx`. `clusterhud-state` now also lists the palette and tone mapping.

Never run on a head unit before; proven only in host tests and emulation (MINI F5x HUD: street, distance, arrow; G30 High: guidance
and picture-in-picture). Docs: `~/Work/clusterhud/docs/ARCHITECTURE.md` ("Installing the service"), `FAMILIES.md`, `INTEGRATION.md`,
`PROTOCOL.md`, `tests/most/emu/NOTES.md`. Prefs are files in `/var/opt/hmi/data/rw/clusterhud/prefs/` (one per key).
1. **Install:** the combined build (step 0.6) with the installer's default (clusterhud as sender). Check the home:
   `ls /var/opt/hmi/data/rw/clusterhud` -> `libclusterhud-svc.so`, `version`, `prefs/`, `users/carplay`. Set `prefs/log` = `2` and
   `prefs/keep` (the service stays up between tries). On a re-install the installer stops a running service with SIGTERM via
   `/dev/shmem/clusterhud-pid` (checking `/proc/<pid>/exefile` is `/bin/cat` where readable): record that the old one went away and
   the HUD was cleared.
2. **Start:** connect the iPhone; the client spawns the service (`LD_PRELOAD=.../libclusterhud-svc.so /bin/cat` via ksh). Record:
   is it running (`pidin -f aA` lists the LD_PRELOAD line; `/dev/shmem/clusterhud-pid` holds its pid), the first lines of `/dev/shmem/clusterhud.log`, whether
   `/dev/shmem/clusterhud-state` exists. If it does not start: the log / `sloginfo` (filter it, it holds the Wi-Fi passphrase: cache
   only) against the QNX assumptions of step 0.6. Nothing is drawn without the service (the app's own drawing is off with chs).
3. **Terminal and caps:** does it find HUDTerminal 82/00 and learn the handles; `clusterhud-state`'s text part: `family=mini-f5x-hud`,
   the hud areas and owners; caps: HUD installed / allowed / available, the picture buffer measured by C04 (expect 120 x 72), the
   arrow box (35,15) 50 x 50, text roles ROAD / DISTANCE / UNIT; bitmap format 0x83, the bitmap box (250 x 116 nominal, extended
   ~410 x 119 at x = -158); `source` MEASURED, not PROFILE. The kept state: `ls` the service's home for `most_tx_00` and the
   learnt handles, copy their contents. Also the palette / tone mapping lines:
   the F54 day colours reported to apps come from the firmware table only (compare with docs/HUD_COLOURS.md).
4. **Guidance:** an Apple Maps route with "CarPlay directions in HUD" on: arrow, street, distance, lanes (the hook draws the 1.5.x
   picture and sends it with `chs_draw`; the service fits and sends it); compare with the 1.5.3 own drawing (photos, BACKUP/ only):
   it should look the same. Watch for: a long street name (the service cuts text lines at 32 characters); the blink (phases of
   max(600 ms, the unit's time per drawing), about 1.2 s on type-0 pacing: judge how it looks); a crash or garbage in the worker
   (QNX worker stack; the hook's shape temporary is ~9 KB as in hud.h).
5. **Transmission type:** the default is 4 (batches in 0x300 over MOST High) with a remembered fall-back to 0. Log: which one it chose
   and why (a refused or unanswered batch). Then force each with `prefs/most_tx` = `4`, `0`, `1` (reconnect or wait for the redraw):
   does guidance draw, how fast (the log's times). Type 4 on the real DSI link has never been tried.
6. **Factory take-over:** start the BMW navigation's own route guidance (and a check-control message if one comes naturally): the
   service must draw nothing while BMW's output is up (no flicker, no mixed arrows), and redraw everything after it ends. Record the
   log's FACTORY begin / end and the redraw time.
7. **Service stopped / killed:** first `kill -TERM $(cat /dev/shmem/clusterhud-pid)`: expect it to clear the HUD and exit (the log's
   last line). Then the hard case: `kill -9` the pid (from the pid file or `pidin -f aA`; never `slay cat`, that kills every cat).
   Expect the watcher's `chs_clear` to clear the HUD, the client to start the service again (within ~10 s) and guidance to come back. Record times.
8. **Never verified on the unit, check while at it:**
   a. The installer finds the running service by `/dev/shmem/clusterhud-pid` and checks `/proc/<pid>/exefile` is `/bin/cat`: run
      `cat /proc/$(cat /dev/shmem/clusterhud-pid)/exefile` by hand. If it is not readable, note what the installer would do then
      (it should still stop the pid from the file, not `slay cat`).
   b. The mm-ipod wrapper's fall-back home `/fs/sda1/opt/hmi/data/ID5` is not followed by the client's default `CLUSTERHUD_HOME`:
      check which home the running service uses (the log / pidin's environment) and that it is `/var/opt/hmi/data/rw/clusterhud`.
   c. The looks through the menu: during guidance change Fill, Blink, the HUD colour (day and night), comma, street, mono and convex
      in the menu and check the HUD follows each, as with 1.5.3.
9. Leave `prefs/keep` and `prefs/log` set for the steps below.

**clusterhud's open items (from the clusterhud session, 2026-12-03): report each back.** After the session send the results to
the "Cluster/HUD service library design" session (`local_8f459a70-217b-4399-b812-ded314b76caa`) as a reply: per item pass / fail /
not reached, the relevant lines of `/dev/shmem/clusterhud.log` and `/dev/shmem/clusterhud-state` (filtered: no phone names, SSID,
BT addresses, street names), the kept state (`most_tx_00`, handles), photo paths (BACKUP/ only), and anything that differed from
1.5.3. Where an item is covered above, the number in brackets.

| # | item | where / what to look for |
|---|---|---|
| 1 | service start from mm-ipod (ksh -> `LD_PRELOAD=.../libclusterhud-svc.so /bin/cat`); QNX assumptions: vsnprintf and signal imports, SOCK_DGRAM = 2, bind / recvfrom / sendto / getsockname from libsocket.so.3, EAGAIN value, `/dev/shmem` write-in-place | (2); on failure the log and filtered `sloginfo` |
| 2 | detection: family mini-f5x-hud, HUD installed / allowed / available, handles, buffer 120 x 72 (C04), arrow box (35,15) 50 x 50, text roles ROAD / DISTANCE / UNIT | (3) |
| 3 | type 4 on the real DSI link: are 0x300 batches answered; if not, one fall-back to type 0, remembered (`most_tx_00`), point limit 40 -> 96 with CAPS_CHANGED in the log; `prefs/most_tx` 0 / 1 / 4 forces one | (5) |
| 4 | picture: 1.5.x arrow, road, distance, unit through `chs_draw`, same as 1.5.3 by eye; lanes, roundabouts; time per drawing against the reported `refresh_ms` (type 0: ~1200 ms) | (4); photos side by side with 1.5.3 |
| 5 | effects: fill toward the turn; blink phases max(600 ms, time per drawing): acceptable at ~1.2 s?; `hud_colour` / `hud_colour_day`; effect colour day vs night (day table from firmware only, never seen in the car); palette index 0 on the F54: transparent (firmware table) or white (one car report)? | (4), (8c); day and night photos |
| 6 | factory take-over: BMW navigation and a check-control warning silence the service completely; the stored drawing comes back after | (6) |
| 7 | lease and recovery: kill the service mid-route (picture cleared? client restarts it and resends?); end the CarPlay session (unplug / phone off; never stop CONN_MOCCA, ask before slaying mm-ipod): areas released after 3 s?; SIGTERM clears the screen and removes `/dev/shmem/clusterhud-pid` | (7) |
| 8 | installer: home with `version` and `users/carplay`; `/proc/<pid>/exefile` readable and `/bin/cat`; `pidin -p <pid> mem` lists preloaded libraries (fall-back path); upgrade over 1.5.3 moves the sender to `chs`; `--cluster most` gives the old sender back; uninstall as last user removes the home | (1), (8a); the `--cluster most` and uninstall checks at the end of the session, then reinstall what stays in the car |
| 9 | worker stack in mm-ipod (hook's shape temporary ~9 KB): any crash or reset of mm-ipod | whole session: `pidin` start times of mm-ipod, `sloginfo` |
| 10 | text: 32 characters per line, long road names shortened correctly; UTF-16 / fall-back coding; comma rule | (4); a route with a long road name; comma on and off |
| 11 | bitmaps (if time): `chs_bitmap_probe` figures for the junction view (250 x 116 nominal, extended ~410 x 119 at x = -158) | `car_session.py caps` (probe figures), `car_session.py bitmap` (pictures), HUD video with sender 1 |

Not testable on the F54 (for the record only): the 6WB palette table, MINI digital tone mapping, SOME/IP guidance and "no
distance" on G-series / Supra, H.264 and PiP output (stubs).

**The steps below, with clusterhud as the sender:**

| step | through clusterhud? | what is missing / how |
|---|---|---|
| 1 install | yes (it is the install of the First step) | the combined build |
| 2 HUD video (software decoder) | yes: `hud_video` sender 1 (chs_bitmap of the decoded picture) | the CarPlay-drop question (reason 248) does not depend on the sender |
| 3 cluster map scale (dpi) | yes for the iPhone side (alt-screen probe, independent of the sender); the HUD picture needs step 2's client | |
| 4.1 pacing (ack 300 / 70 / 50) | **no** | clusterhud has no raw call or pacing setting; its own pacing is internal (log times only). Run on the test channel only if decided so in the car |
| 4.2 tx 4 batches | yes: `car_session.py tx 4` / `tx 0` with `car_session.py bitmap` | |
| 4.4 partial redraw (patch, 21F, pile-up, 0x14 swap) | **no** | no raw calls; the service replaces the whole picture (one drawing / bitmap per area). The answers would change how the service sends |
| 4.5 ImageGetSize | yes | the service asks C04 itself: caps / `chs_bitmap_probe` answer (`source` MEASURED) in `clusterhud-state` and the log |
| 4.6 C05 over MOST High (type 1, ~2 KB calls) | yes | `car_session.py tx 1` then `car_session.py bitmap ...`: the service sends C05 in segments of up to 2002 bytes (`src/backend/most_hudterm/draw.c` `bmp_seg_bytes`); the log's times against `tx 0` |
| 5 cluster scene URLs | yes (alt-screen probe, independent of the sender) | the HUD view of each URL with `hud_video` sender 1 |
| KI list, Tf2 / Tf3 texts, raw `vis` / `raw` probes (`/var/hud_probe.sh`) | **no** | test channel only |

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

## Step 5: CarPlay cluster scene URLs (showUI) (30 min, needs step 0.4)

We send only `maps:/car/instrumentcluster/map` (`AS_MAP_URL`, `src/altscreen.h`). Other projects use more. The iPhone's parser
(DashBoard `-[DBInstrumentClusterURLHandler applySettingsForClusterURL:toSceneSettings:]`): key names case-sensitive, values
lowercased, unknown keys ignored, an unsupported path rejected whole. All of this is from other people's decompiles and logs, NOT
verified by us. Sources (GitHub): luka-dev/mib2q-carplay-rgi (`hook/altscreen/altscreen_hook.c`,
`docs/cluster-and-rgi/THIRD_PARTY_NAV_APPS.md`), kamgurgul/mib2q-carplay, yuedizhibo/MHI2Q-CarPlay-AltScreen,
harman-f/mhi2_altscreen_carplay, shihabal3amri/DiPlay, f-io/LIVI, joeyQuery/MHI2-altScreen, perkthefox/mst2-cluster-nav,
1mikew/mst2-altscreen-carplay, blacktop/ipsw-diffs.

How: an Apple Maps route running, the cluster stream on the Mac (`clusterlive.py`) and/or the HUD video (step 2). For each URL, one
at a time: `echo '<url>' > /var/opt/hmi/data/rw/carplaymenu/alt_screen_url` (single quotes: the URLs hold `&` and `?`), wait for the
log's `showUI <url>` line and ~10 s of pictures. Record for each: map / turn card / ETA / speed limit / compass drawn?, safe area and
where the map's car (puck) sits, the stream's bit rate, a black picture, a refusal in the log, a CarPlay drop (`TEARDOWN`). A cluster
picture each (below). If a URL drops the session: reconnect, note it, go on with the next.

**A picture for every URL** (no published side-by-side set exists; the only written reference is harman-f/mhi2_altscreen_carplay
`docs/testing/NAV_COMPOSITION_MATRIX_2026-09-27.md`: root = normal map; /map = wider, more zoomed out; /instructioncard = dark grey
surface with the maneuver text on Apple Maps, black on Waze; maneuverLayout left / right moves the card and shifts the map centre
the other way):
- For each URL a screenshot of the cluster picture (`clusterlive.py` frame, or the HUD) and/or a photo, same view each time (same app,
  same route state, ideally stopped before the same junction).
- File name from the URL: `<nr>_<url>` with `:` `/` `?` `&` `=` replaced by `_` and runs of `_` collapsed, e.g.
  `07_maps_car_instrumentcluster_showETA_yes_maneuverLayout_topAligned_showSpeedLimit_no.png`; the app as a suffix when repeated
  (`_apple`, `_google`). Kept in `BACKUP/session-<date>/cluster-urls/` only: car data, never committed (they show real places).
- Repeat 1-3 (root, /map, /instructioncard) with Apple Maps AND with Google Maps if it is on the phone (Waze has no cluster URLs of its
  own but shares the `maps:` namespace: a try if time allows).
- One shot with our own HUD arrow drawing (clusterhud guidance) at the same time as a card URL (1 or 6-8): does the phone's card
  repeat what the HUD already shows?

Results table (fill in the car):

| nr | URL | app | map | card | ETA | speed limit | compass | puck / safe area | bit rate | drop / black | photo |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 1 | maps:/car/instrumentcluster | Apple | | | | | | | | | 01_..._apple.png |
Before the first URL: record the iPhone's own offer list (`altScreenURLs`; Maps should offer the three `maps:` URLs, Now Playing
`nowplaying://`, other apps their `carPlayInstrumentClusterURLSchemes`) and whether it sends `suggestUI {urls}` (stock answers -6714).

A. Base paths:
1. `maps:/car/instrumentcluster` (itemType 3: map + turn card + ETA, "anyContent")
2. `maps:/car/instrumentcluster/map` (itemType 1: map only; today's)
3. `maps:/car/instrumentcluster/instructioncard` (itemType 2: card only; DiPlay saw 0-5 kbit/s against 0.3-4 Mbit/s for the map)
4. `maps:/` (in luka's suggest list; untested anywhere)
5. `nowplaying://` (Now Playing offers it; untested)

B. Query keys (for reading the results): `showETA`, `showSpeedLimit`, `showCompass` = `yes`/`1` on, `no`/`0` off, `user` (the user's
   setting), absent = off; `maneuverLayout` = `topAligned` / `leftAligned` / `rightAligned` (any other value, `no` or empty = automatic,
   may still reserve side width); `mapsPresentation` = `anycontent` / `map` / `instructioncard`.

C. Variants other projects use:
6. `maps:/car/instrumentcluster?showETA=yes&maneuverLayout=leftAligned&showSpeedLimit=no` (luka)
7. `maps:/car/instrumentcluster?showETA=yes&maneuverLayout=topAligned&showSpeedLimit=no` (luka)
8. `maps:/car/instrumentcluster?showETA=yes&maneuverLayout=rightAligned&showSpeedLimit=no` (luka)
9. `maps:/car/instrumentcluster/map?showETA=no&maneuverLayout=topAligned&showSpeedLimit=no` (luka: cards hidden while their own arrow
   draws; the plain root kept Maps' card + ETA even with showETA=no)
10. `maps:/car/instrumentcluster/map?showETA=no&maneuverLayout=no&showSpeedLimit=no` (luka's older form, "no" = automatic)
11. `maps:/car/instrumentcluster?showETA=no&showSpeedLimit=no&showCompass=no` (kamgurgul's default)
12. `maps:/car/instrumentcluster?showETA=yes&showSpeedLimit=yes&showCompass=yes` (kamgurgul's earlier builds, all on)
13. `maps:/car/instrumentcluster/map?showETA=yes&maneuverLayout=topAligned&showSpeedLimit=yes&showCompass=yes` (kamgurgul; no
    maneuverLayout on the card URL: rightAligned pushed card and puck)
14. `maps:/car/instrumentcluster/map?showSpeedLimit=user&showCompass=user&showETA=no&maneuverLayout=` (yuedizhibo, captured from a
    stock setup: empty maneuverLayout)
15. `maps:/car/instrumentcluster?showSpeedLimit=user&showCompass=user&showETA=no&maneuverLayout=leftaligned` (yuedizhibo)
16. `maps:/car/instrumentcluster?showSpeedLimit=user&showCompass=user&showETA=no&maneuverLayout=topaligned` (yuedizhibo)
17. `maps:/car/instrumentcluster?showSpeedLimit=user&showCompass=user&showETA=no&maneuverLayout=rightaligned` (yuedizhibo)
   (perkthefox, harman-f, 1mikew: the same keys, card left / right / top; harman-f keeps the bare root as the stock baseline. LIVI:
   root (Auto), /map, /instructioncard, initial URL root. DiPlay: initial URL /map; without an initial URL only a black frame.)

D. Private `nextGenHostedContent:` family (iOS 18.3+, strings from public IPSW diffs of DashBoard; whether a head unit may select
   them at all is unknown; may drop the session): LAST, after everything above is recorded.
18. `nextGenHostedContent:/?altScreenPresentation=`
19. `nextGenHostedContent:/?altScreenPresentation=deck` (iOS 26.2)
20. `nextGenHostedContent:/?altScreenPresentation=passengerDisplay`
21. `nextGenHostedContent:/maps/?altScreenPresentation=dcaCarousel`
22. `nextGenHostedContent:/maps/?altScreenPresentation=dcaCarousel&maneuverLayout=topAligned` (18.5 beta)
23. `nextGenHostedContent:/maps/?altScreenPresentation=mapsMediaCarousel&showETA=yes&maneuverLayout=leftAligned`
24. the same as 18-23 with `&mapsPresentation=anyContent` appended; `altScreenPresentation:/passengerDisplay` (18.3 era, later removed)

Afterwards: back to `maps:/car/instrumentcluster/map` (or the best one found: it becomes `AS_MAP_URL` if it is better for the HUD,
e.g. a map without card if our own arrow draws, or the card alone for a cheap HUD picture). Record the table in this file.

## Finish

`hud_video` and `alt_screen` as the session decided (or removed with `sh tools/altscreen_car.sh restore`); copy `cppip.log`,
`cppinch.log`, `carplaymenu.log` to `BACKUP/`. Record the results in this file / `docs/in-car-runbook.md`, then commit (no car data).
