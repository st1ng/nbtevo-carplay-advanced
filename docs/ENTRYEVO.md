# CarPlay directions in the HUD on Entry Evo / EntryNav2 (emulation only)

Entry Evo head units (Linux, EGLIBC 2.15, ARMv7 hard-float) run Cinemo's CarPlay (`CARPLAY.service`), not mm-ipod, so the NBT Evo hook
has nothing to hook. The decoding and the drawing are the NBT Evo ones, unchanged:

- `src/rghook.c` decodes the iPhone's iAP2 route guidance (0x5201, 0x5202, 0x5204) and writes the same routeguidance record as 1.5.x;
- `src/rgchs.c` + `src/rgchsdraw.cpp` draw it as 1.5.x did and hand the drawing to the clusterhud service (its Entry Evo build,
  clusterhud branch `entrynav2-research`), which sends it to the HUD over vMOST.

`src/rgentry.c` (`librghook-entry.so`, `./build_entrynav2.sh`) compiles `rghook.c` in, sets its libc pointers to Linux wrappers (QNX
open flags and clock number translated; `clock_gettime` from librt on 2.15) and takes the iAP2 messages from a TCP feed:
`RGHOOK_FEED=<ip>:<port>` (default `10.0.2.2:5299`), bare iAP2 control messages both ways. It sends StartRouteGuidanceUpdates (0x5200,
component 0x0F0E) on connecting, as rghook.c injects it on NBT Evo.

`tools/entryevo_phone.py` is the emulated iPhone on the computer: IDEmu's `tools/iap2/fakephone.py` route (right turn onto Baker Street,
roundabout, arrival, with lanes) sent as an iPhone sends it.

## Run (2026-12-10)

IDEmu's Entry Evo (`entryevo-mini-f54`, branch `claude/entryevo-6wa-chain` with the MOST tap/inject), HMIEmu's MINI 6WA (`mini-f5x-hud`,
old units) with the MOST High switch `INIC_MHP_LIVE=all`, `hmiemu bridge idemu ... --raw-most --most-network --nav-setup --answers`. In the
guest: the clusterhud service (`CHS_KEEP=1 CHS_MOST_HOSTS=101`), then

    RGHOOK_FEED=10.0.2.2:5299 RGHOOK_PPS=/tmp/routeguidance RGHOOK_LOG=/tmp/rghook.log RGHOOK_CFG=/tmp/cpcfg CLUSTERHUD_HOME=/tmp/chs \
      LD_LIBRARY_PATH=/usr/local/lib LD_PRELOAD=librghook-entry.so sleep 900

Result: the HUD showed "Baker Street", the distance and the right-turn arrow with its lanes; at the route's end (Arrived, NoRouteSet) the
picture was taken back.

## Not done

- The real source: a preload into Cinemo's CARPLAY that adds the route-guidance component and passes the 0x52xx messages to
  `rge_message()` (clusterhud docs/ENTRYNAV2.md step 5). Needs Cinemo's CARPLAY from the car's version and a real iPhone to test.
- Installer, boot-crash guard, menu switches (read from `RGHOOK_CFG`), a car.
