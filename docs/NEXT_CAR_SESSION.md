# Next car session: CarPlay cluster screen, "now playing" in the HUD, bitmap pictures (MINI F54, HMI 1703)

The plan for the next session in the car, in order. Each step says what to run, what to expect and what to record. Run everything from
this branch's worktree (`claude/altscreen-pip-stub`, path `~/Trees/nbtevo-carplay-advanced/altscreen-pip-stub`): it has every tool and
the plugin build named here. Background: `AGENTS.md` ("CarPlay alternate-screen probe", "G30 picture-in-picture on the unit", the test
channel and `hud_c05.py --f54`); last session's results: `docs/in-car-runbook.md` on `claude/keen-jang-dead7d`.

## Where things stand (2026-12-02)

- The car: MINI F54, NBT Evo HMI `ID5_1703-490-1650ZD Build 139`, F54 HUD (MOST HUDTerminal 82/00). Installed: the plugin from
  `claude/altscreen-logging` as of `2e60438` (test channel v2, the deep-logging alt-screen probe). `alt_screen` is removed: plain
  CarPlay works.
- Known from 2026-11-30:
  - **C05 pictures on the F54 HUD:** 16-bit RLE, plain ARGB1555 (red in the high bits), pixel pairs pre-swapped, on junction view
    0x13 under frame 3; `hud_c05.py --f54` does all of it.
  - **The plugin of that day cut test-channel calls at 128 bytes and batches at ~8 KB.** The build installed in step 0 has test
    channel v2 (448-byte calls) and ack pacing.
  - **Distance / arrival on the cluster work:** km, miles, 14:30.
  - **CarPlay's cluster screen:** the iPhone accepts our second display when it is described as LIVI's receiver does it
    (`alt_screen` third number 2) and asks for stream 111. Its connection to us, its key and the decoding are untried.
- Not testable here: the G30 picture-in-picture (needs a G30); it ships off (`pip` switch) and stays off.

## Ground rules

- Never stop `CONN_MOCCA` (its watchdog resets the unit). Reboot only with the installer's `restart` or the menu's "Restart to apply".
- Ask before anything outside this plan that changes the car (system partition, coding, other packages, network addresses).
- Car data stays in `BACKUP/` (gitignored): logs, captures, decoded pictures, photos. Never commit phone names, addresses, VIN, real
  street names. Photos of the HUD are for the conversation only.
- If CarPlay stops connecting after an `alt_screen` try: `sh tools/altscreen_car.sh restore` (it brought CarPlay back every time).

## Step 0: install and prepare (10 min)

1. `git log --oneline -1` (expect `fb27aa1` or later), `./carplay-advanced.sh status --yes` (the unit answers, HMI 1703, the plugin installed).
2. `./carplay-advanced.sh install --yes --restart-hmi --cluster most` (one reboot, about 2 minutes). This build adds ack pacing,
   the decryption of stream 111 on the unit and `libcppip.so` (off without the `pip` switch).
3. Put the probe on the unit again: `ssh ... 'on -f hu-omap ksh -c "cat > /var/hud_probe.sh"' < tools/hud_probe.sh` (the tools'
   SSH login is the installer's; `tools/hud_c05.py` and `tools/altscreen_car.sh` connect by themselves).
4. Connect the iPhone, no route; "CarPlay directions in HUD" on.

## Step 1: CarPlay's cluster screen (stream 111) (30 min)

1. `sh tools/altscreen_car.sh try "640 480 2 1 2 16"`: our port for stream 111, the bytes (16 MB) and key kept, decrypted on the unit into
   `/dev/shmem/cluster.h264`. Connect the iPhone, start an Apple Maps route, wait 30 s. Record: does CarPlay connect, does the main
   screen show, does it stay.
2. `sh tools/altscreen_car.sh fetch`. In the summary look for:
   - `stream 111: accept` (the iPhone connected to our port) and growing `bytes`;
   - `frames decrypted, N not`: all "not" = wrong key or nonce; compare the `derive: salt ...` lines of the stock 110 key with ours
     (`DataStream-Salt<id>`, `DataStream-Output-Encryption-Key`);
   - `cluster-newest.png` (the unit's own decryption) and `cluster-from-raw.h264.png` (decrypted on the Mac): the cluster map.
3. If the map decodes: `sh tools/altscreen_car.sh live` (the map on the F54 HUD every 5 s; Ctrl-C to stop). Then the rate (20 s each,
   note how often the picture changes and the log's `test channel ran N calls in T ms (ack paced: ...)`):
   `live --seg 118 --pace 20`, `live --seg 438 --pace 20`, `live --seg 438` (ack pacing); then with the best one `--size 248x186`
   and `--size 300x148`.
4. If CarPlay drops with 111 taken: `sh tools/altscreen_car.sh try "640 480 2 1 1"` (111 refused): does the main session then survive?
5. `sh tools/altscreen_car.sh survey` (read-only): what the unit offers for decoding on the unit (decides whether the PiP's decoder
   design can serve the F54 HUD without the Mac).
6. `sh tools/altscreen_car.sh restore`.

## Step 2: "now playing" in the HUD through the cluster's own list (KI list) (20 min)

The cluster has a list view of its own in the HUD (the one the car shows for media on steering-wheel presses), fed over MOST FBlock
CA/00 (C01 info, C02 content, C03 position; layouts from the F54 HUD firmware in HMIEmu, which drew them). Untried in a car: whether
the cluster takes it from our client.
1. "CarPlay directions in HUD" on, no route, CarPlay connected (music playing or not).
2. `python3 tools/hud_kilist.py now "Artist - Song Title" --push`. Expect in the HUD: `<<<` / the title in orange / `>>>`. Photo.
3. `python3 tools/hud_kilist.py list "Track 1" "Track 2" "Track 3" --playing 2 --push` (a scrolling list, checkmark on 2), then
   `python3 tools/hud_kilist.py hide --push`.
4. Nothing shows: `ksh /var/hud_probe.sh log 40` for `in  ca/00` answers (an ErrorAck names the problem); try `--gap 4000` (the
   emulator needed slow pacing) and a new `--counter`; press the steering-wheel media button once (the car's own list), then try again
   while it shows; long texts (more than ~11 characters) need MOST segmentation, which the DSI client is expected to do (check).
5. Record what shows, for how long, and whether the car's own list replaces ours. If it works, the next build feeds it from mm-ipod's
   now-playing data (`tools/hu_discover.py` found the PPS objects).

## Step 3: bitmap pictures (C05) on the F54 HUD (15 min)

1. `python3 tools/hud_c05.py pattern bands 100x40 --f54 --clear --visible --push`: red, green, blue, white, orange in order (mixed
   colours check the channel order).
2. The rate with this build: `pattern gradient 248x116 --f54 --clear --visible --push` with `--seg 438` and `--pace "ack 200"`
   (default) and with `--pace 20`: the plugin log's `ran N calls in T ms` for each. Note `busy retries` or `timed out`.
3. The largest useful size: `pattern frame 356x144 --f54 ...` (the frame drawn whole? where are its edges?).
4. `card --cover <a picture> --title "Title" --artist "Artist" --drawn 200x64 --colours 32 --f54 --clear --visible --push`.

## Step 4: only if time is left

- The arrow and lanes on a real CarPlay route in the HUD (the Mapbox lane drawings are not in the car yet).
- Distance / arrival again with `eta` (already working; only for the unit 4 question).

## Finish

`sh tools/altscreen_car.sh restore` if an `alt_screen` is still set; `python3 tools/hud_kilist.py hide --push`; `eta off`;
copy `/dev/shmem/carplaymenu.log` and `/dev/shmem/cppinch.log` to `BACKUP/`. Record the results in `docs/in-car-runbook.md` and the
shared notes, then commit (no car data).
