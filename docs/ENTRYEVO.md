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

## Build

    TARGET=entrynav2 ./build.sh                                   # in the clusterhud checkout, branch entrynav2
    CLUSTERHUD_SRC=<that checkout> ./build_entrynav2.sh           # here; needs a copy of the unit's root file system (ENTRY_ROOTFS)

`plugin/entrynav2/` (committed, as `plugin/` is): `librghook-cinemo.so` (the preload for CARPLAY), `librghook-entry.so` (the same
fed over TCP, for emulation), the clusterhud service for Entry Evo (`libclusterhud-svc.so`, `clusterhud.version`, the optional
`clusterhud.service`). The NBT Evo `plugin/` stays built against clusterhud 0.3.0 (`./build.sh` with that checkout).

## Run (2026-12-10)

IDEmu's Entry Evo (`entryevo-mini-f54`, branch `claude/entryevo-6wa-chain` with the MOST tap/inject), HMIEmu's MINI 6WA (`mini-f5x-hud`,
old units) with the MOST High switch `INIC_MHP_LIVE=all`, `hmiemu bridge idemu ... --raw-most --most-network --nav-setup --answers`. In the
guest: the clusterhud service (`CHS_KEEP=1 CHS_MOST_HOSTS=101`), then

    RGHOOK_FEED=10.0.2.2:5299 RGHOOK_PPS=/tmp/routeguidance RGHOOK_LOG=/tmp/rghook.log RGHOOK_CFG=/tmp/cpcfg CLUSTERHUD_HOME=/tmp/chs \
      LD_LIBRARY_PATH=/usr/local/lib LD_PRELOAD=librghook-entry.so sleep 900

Result: the HUD showed "Baker Street", the distance and the right-turn arrow with its lanes; at the route's end (Arrived, NoRouteSet) the
picture was taken back.

## Inside Cinemo's CARPLAY: librghook-cinemo.so (src/rgcinemo.c)

Cinemo (002_079) implements iAP2 route guidance completely; CARPLAY never turns it on. The preload (`LD_PRELOAD` into CARPLAY)
interposes `CinemoCreateIAP`, swaps the new ICinemoIAP's `Open` (vtable +0x14, in a copy of the vtable) and in it:
- adds to the identification pool (CinemoIAPConfig +0x04) `IAP_RGD_COMPONENT_NAME` and the five `IAP_RGD_MAX_*` at index 1
  (Cinemo searches from 1; an entry at 0 fails identification) and 0x5200/0x5203 to `SEND_MSGS`, 0x5201/0x5202 to `RECV_MSGS`
  (Cinemo does not add them);
- sets the route guidance listener (CinemoIAPConfig +0x34; without one Cinemo drops the updates);
- after the real `Open` returns 0 (identification accepted), calls `StartRouteGuidanceUpdates({1, &id})` (vtable +0x10c; 13 =
  not open), retried for 10 s.
Cinemo's two callbacks get its decoded structs (0x78 / 0x44 bytes); they are written back as iAP2 0x5201 / 0x5202 and handed to
rghook.c's decoder, so the rest is the NBT Evo path. This Cinemo ignores lane guidance and exit info: arrows, distances, roads.
The layout and the call sequence come from our own disassembly of 3bb8 002_079_004 (addresses in the session notes'
cinemo-rgd.md).

Checked in the emulated unit (2026-12-10), no iPhone:
- `RGCINEMO_SELFTEST=1` (outside CARPLAY, on the real libNmeSDK): CinemoCreateIAP interposed and Open hooked; every
  identification item accepted (the pool holds 1 route guidance component and 2 message ids per list); Start before Open = 13.
  Then a route through the two callbacks in Cinemo's struct layout: the 6WA HUD drew "Station Road" and the left-turn arrow.
- Preloaded into the real CARPLAY: it loads and CARPLAY runs on. CARPLAY reports itself off in the emulator (coding / feature
  activation 0 0 0), so it never opens an iPhone link there.

Not checked: a real `Open` with an iPhone (Bluetooth `iap://dbus://<mac>/3` through the Entry Evo BT stack's D-Bus, or the Wi-Fi
transport inside the CarPlay session), the phone's acceptance of the component, the updates arriving. Emulating that needs
CarPlay switched on in CARPLAY, a stand-in for the BT stack's D-Bus iAP2 interface and one for the Apple authentication chip
(I2C), plus a link-level phone (IDEmu's fakephone).

## Lanes and exit info (the link hook)

This Cinemo drops lane guidance (0x5204, 0x5201 fields 16-18) and exit info (0x5202 fields 12 on), never asks for them (its route
guidance component has fields 0-6 only, its StartRouteGuidanceUpdates the component id only), and ignores 0x5204 (logged). So the
preload also interposes `NmeTransport::Send` / `NmeTransport::Recv` (libNmeBaseClasses, called by libNmeVfs's iAP2 link through its
PLT; every Send carries one whole link packet, Recv a byte stream, the same on every transport) and runs rghook.c's NBT Evo link code
there (RGE_CINEMO): the component gets the lane fields 7 and 8, Cinemo's own 0x5200 the SourceName / SourceSupportsRouteGuidance /
SupportsExitInfo requests (lengths and checksums fixed, numbering unchanged: nothing is injected), 0x5204 is in RECV_MSGS, and every
incoming 0x5201 / 0x5202 / 0x5204 is decoded whole and handed on unchanged. Cinemo's listener then stays quiet (it is the fallback when
the link hook sees nothing). `RGHOOK_CINEMO_LINK=0` turns the link hook off.

Checked in the emulated unit with `RGCINEMO_SELFTEST=link` (the real NmeTransport::Send / Recv on a stand-in transport): the
identification 113 -> 125 bytes with the lane fields, checksums valid; StartRouteGuidanceUpdates 22 -> 34 bytes with SupportsExitInfo;
521 bytes of a phone's IdentificationAccepted, an off-ramp maneuver with ExitInfo "23B", its lanes and three updates through Recv in
7-byte pieces, unchanged, decoded (lanes 1/0, 1/0, 2/45). The 6WA HUD drew the off-ramp arrow with the three lanes.
The exit number (ExitInfo, or "Take exit 23B" in the description) now leads the HUD's street line on exit maneuvers, as on the
KOMBI: "Exit 23B  Ring Road" (rgchs.c, so every librghook-chs build has it, NBT Evo included; also in
chs_guidance.road for clusters that draw their own picture). Seen on the emulated 6WA: "Exit 23B  Ring Road", 300 m, arrow, lanes.

## Not done

- A car test of librghook-cinemo.so with an iPhone, and the systemd drop-in that preloads it into CARPLAY.
- Installer, boot-crash guard, menu switches (read from `RGHOOK_CFG`), a car.
