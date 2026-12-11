# Filtering one Check Control message on the head unit

Status (2026-12-11): steps A and B are in src/cpm.cpp + src/ccfilter.h (tests/test_ccfilter.py), built, not yet run in the car or
in IDEmu. The hooks are installed on 1703-490 Build 139 only when Tester options > "Check Control filter" is on (switch file `cc_filter_on`, read at
start; off by default since 2026-12-11: the drive after the hooks went in had several restarts and a lagging map, cause not known); they log every
message, and the test switch `cc_filter` lists the IDs to drop.

The request: the MINI F54 (NBT Evo, HMI `ID5_1703-490-1650ZD Build 139`) shows the Check Control message
**"Transmission – Secure vehicle with parking brake"** on the head unit every time the car stops and the parking brake is not set.
The aim is to stop the head unit's popup for that one message and leave every other message alone.

Seen in the car (2026-12-11): the message opens a **full popup that covers the whole CarPlay screen** (not a bar on top), every
time the car stops without the parking brake. That popup is `CCarVehicleStatusCcmPopupActivity`, started by the listeners
`CDevCarCCMDriverMOST` calls on its popup path (section 2). The patch below stops exactly that path for one CC-ID.

What the head unit can and cannot change: the **instrument cluster** decides that the message exists and draws it in its own display
(and in the HUD). The head unit only receives it and shows its own popup plus an entry in *Vehicle status → Check Control messages*.
A plugin in the head unit can drop the **head-unit popup**. It cannot hide the message in the cluster. It should not touch the
Check Control list (the message stays visible there, which is the safe choice for a warning).

## 1. The message and its CC-ID

### The text

The F54's cluster is `KOMBI-MINI_M` (6WA, MOST; see HUD_COLOURS.md). The text tables of that cluster family are in the
HMIEmu set-up `~/.hmiemu-dev/w6wb/mini-f5x-hud` (built from PSdZ `swfl_000023c8` 010_002_000, `23ca` 010_000_003, `23cb`
010_003_000 and `23cc` 010_002_000; the texts are plain 8-bit/UTF-8 in `live/<run>/flash.0.bin`). There the message reads:

| Text set | Heading | Long text |
|---|---|---|
| UK English | `Transmission` | `Secure vehicle with parking brake when stationary.` / `Have the problem checked by your Service Partner.` |
| US English | `Transmission:` | `Secure vehicle with parking brake when stopped. Consult service center.` |

The cluster sends its own texts over MOST (see section 2), so the head unit's `text.db` is not involved. That explains why a
plain grep on the car found nothing: `/opt/hmi/ID5/data/ro/mini/db/text.db` (4.3 MB) is a compressed `0xDECAFBAD` container with
35 language blocks, and it does not hold the Check Control texts anyway.

### The CC-ID: not confirmed yet

The CC-ID could not be read with certainty without the PSdZ data. `/Volumes/External` was not mounted during this research, so
the KOMBI coding and CC tables of 4.59.40 were not available. What was found:

* In the cluster's long-text pointer table (`flash.0.bin` 0x379430, 695 entries of 4 bytes; 310 of them point at one default
  text, so the table looks indexed by number with gaps), this message is **entry 631 (0x277)**, between "Time and date" (629) /
  "Drivetrain fault" (630) and "Drivetrain fault" (632). The pointers in that table do not line up with the string starts of this
  copy for most entries (only 29 of 695 do), so the table may belong to another text block of the same layout. Entry 631 is a
  lead, not the CC-ID: it was not checked whether the index equals the CC-ID.
* Public CC lists (third party, mostly E-series to 2016) do not have this exact message. They name nearby IDs, such as
  "Transmission position P only" = 174. Those are not this message.

**How to get the CC-ID for certain** (cheapest first):

1. **The plugin logs it** (step A of the plan below): with the log-only hook installed, one stop without the parking brake writes
   `CarPlayMenu: CC id 0x… type …` to the plugin log. This gives the exact ID the head unit gets, with no guessing.
2. With `/Volumes/External` mounted: the KOMBI-MINI_M CAFD/SWFL in `/Volumes/External/PSdZ_4.59.40/psdzdata` and the HMIEmu
   unit set (see memory note psdz-4-59-40-clusters-media) hold the cluster's own CC table. Look for the record that points at the
   text above.
3. ISTA/ISPI on the car shows the CC-ID with the stored Check Control entry.

## 2. How the NBT Evo HMI receives Check Control

All addresses are HmiMain3D of `ID5_1703-490-1650ZD Build 139` (the `hmi-a32277d2…` copy in `~/.cache/carplay-advanced`).

`CDevCarCCM::init` picks a driver from the coding of the cluster type (`KOMBI_CIC`):

| Coding | Driver | Source of the messages |
|---|---|---|
| `KOMBI_LOW` | `CDevCarCCMDriverCAN` | CAN Kombi |
| `KOMBI_MID` / `KOMBI_HIGH` | **`CDevCarCCMDriverMOST`** | MOST FBlock **KombiInterface 0xE0**, instance 0 |
| Ethernet | `CDevCarCCMDriverETH` / `CDevCarCheckControl` | SOME/IP `KombiInterface` / `KombiInterface_2` (G-series) |

The F54 with KOMBI-MINI_M is coded `KOMBI_MID` (the IDEmu env `mini-f54-1703` also runs with `"cluster": "mid"`), so the path is
MOST. KombiInterface functions the HMI knows (`idemu/data/hmi_most_map.json`):

| FktID | Name | Use |
|---|---|---|
| 0x200 | `NewCCMessage` | a new message (popup) or its removal |
| 0x203 | `RequestCCMsg` | details of one message |
| 0x204 | `CCRolle` | the whole list ("CC roll", the Vehicle status list) |
| 0x205 | `CCRolleID` | list identifier |

### NewCCMessage (0xE0/0 FktID 0x200, Status)

Deserializer: `CPxyKombiInterface::CNewCCMessage` vtable 0x38109a0, Status handler 0x21ea2e8. Field order on the wire and where it
is kept in the proxy object (field widths of the two enum readers are not verified):

| # | Field | Reader / limit | Proxy offset | Meaning (from its use) |
|---|---|---|---|---|
| 1 | u8, must be 0 | 0x207aca8 | – | non-zero = error 0x0E |
| 2 | u8 enum, max 3 | 0x207fa10 | +0x78 | 0 = **remove** the message, otherwise new |
| 3 | u16 | 0x207ff58 | +0x7c | **CC-ID** |
| 4 | u16 | 0x207ff58 | +0x7e | second ID (symbol?) |
| 5 | enum, max 5 | 0x21f1818 | +0x80 | colour (`mapToColor`)? |
| 6 | string, max 100 | 0x207fd9c | +0x84 | heading |
| 7 | string, max 512 | 0x207fd9c | +0x88 | long text |
| 8 | enum | 0x21ea2b0 | +0x8c | **type**: 0 = A, 1 = B, 2 = C |
| 9 | u8 | 0x207f880 | +0x90 | flag |

### The popup decision: `CDevCarCCMDriverMOST::onPxyNewCCMessage` (0x154de9c)

It reads the proxy fields into locals: CC-ID at `[fp,#-0x18]`, remove/new at `[fp,#-0x2c]`, type at `[fp,#-0x28]`, the strings
at `[fp,#-0x30]` / `[fp,#-0x34]`. Then:

* `[fp,#-0x2c] == 0` (remove): if a popup is active (`this+0x44`) and its ID (`this+0x48`) is this CC-ID, it clears it and tells the
  listeners ("Remove request for active CCM"). Otherwise: "Removal request for CCM that's not the active one - ignore".
* New message: it builds the CCM record (local at `fp-0x12c`, ID in its first halfword), updates the matching entry of the CC roll,
  then decides at **0x154e2f0**:

```
0154e2f0  e59f31a0  ldr   r3, [pc, #0x1a0]     ; -0x118
0154e2f4  e24b1014  sub   r1, fp, #0x14
0154e2f8  e19130b3  ldrh  r3, [r1, r3]         ; record's CC-ID
0154e2fc  e3530000  cmp   r3, #0
0154e300  0a000033  beq   0x154e3d4            ; ID 0 -> "Type C ... -> ignored"
0154e304  e51b3028  ldr   r3, [fp, #-0x28]     ; type
0154e308  e3530001  cmp   r3, #1
0154e30c  8a000030  bhi   0x154e3d4            ; type C -> "Received CCM Type C with id 0x%x. -> ignored"
0154e310  ...                                  ; type A/B: "Received CCM Type A or B with id 0x%x. ->popup"
0154e348  ...  this+0x44 = 1, record -> this+0x48, every listener's vtable+4 (the popup activity)
```

So the HMI already has a "do not pop up" path for type C messages. **Sending our CC-ID down that path is the whole filter.** The
message still goes into the CC roll (`onPxyCCRoll`, a separate function), so it stays in Vehicle status, and a later removal for it
is ignored harmlessly (it is not the active popup).

The trace lines at 0x154e320 / 0x154e33c are only written when the HMI's trace levels 0x40 / 0x04 of that channel are on, which
they are not by default. That is why the car's sloginfo shows no CC lines.

On the SOME/IP path (`CDevCarCheckControl::handlePopupRequest`, string ref at 0x152dda0) the same "ignored because type C" rule
exists. It is not used on the F54.

## 3. Patch plan for src/cpm.cpp

Two steps. Step A gets the CC-ID, step B filters it. Both use the existing `patchWords` machinery (every original word is
compared before anything is written, so another build changes nothing).

### A. Log-only hook (first car session)

Replace the two words at **0x154e304 / 0x154e308** with a jump to a trampoline, as `installCtlHook` does:

| Address | Original | New |
|---|---|---|
| 0x154e304 | `e51b3028` (`ldr r3, [fp, #-0x28]`) | `e51ff004` (`ldr pc, [pc, #-4]`) |
| 0x154e308 | `e3530001` (`cmp r3, #1`) | address of the stub |

Stub (ARM words in an `mmap` RWX page, like the touch/knob trampolines):

```
push  {r0-r2, ip, lr}
ldrh  r0, [fp, #-0x18]        ; CC-ID
ldr   r1, [fp, #-0x28]        ; type
ldr   ip, =ccFilter           ; u32 ccFilter(u32 id, u32 type): returns the type to use
blx   ip
mov   r3, r0
pop   {r0-r2, ip, lr}
cmp   r3, #1
ldrhi pc, =0x154e3d4          ; "type C -> ignored" path
ldr   pc, =0x154e310          ; popup path (the original bhi at 0x154e30c is skipped)
```

`ccFilter` writes `CarPlayMenu: CC id 0x%x type %u` with `logLine` (one line per message; these are rare) and returns `type`
unchanged. Nothing else in the HMI changes, so the risk is the same as the knob hook. The hook goes in `applyAtStart` (only when
`g_build` is 1703 Build 139 for now; the other builds need the anchor in `tools/hmipatterns.py` and `carplay-advanced.sh` first).

In the car: stop once without the parking brake, read the log, note the ID. Also check that the other messages of that drive show
their IDs, and that the popup still appears (A changes nothing).

### B. The filter

`ccFilter` returns 2 (type C) when the ID is in the filter list and logs `CarPlayMenu: CC id 0x%x filtered`. The list:

* a test switch first (`cc_filter <id>[,<id>...]` in the plugin's switch file, like `screen_size`), so the car session can try it
  without a menu change;
* later, if wanted, a menu row "Hide 'secure vehicle with parking brake' popup" (hmi-menu skill: `plugin/CarPlayMenu.xml`,
  `src/texts.py`, `g_options`). One fixed row is better than a free ID list in the iDrive menu.

Simpler variant without a stub (one fixed ID, ID < 256 or any ARM immediate): rewrite 0x154e2f0–0x154e314 in place so that a
`cmpne r3, #ID` follows the `cmp r3, #0`. That needs one word more than the 8 there, so it has to drop the trace call at
0x154e310–0x154e328 (`b 0x154e32c`). It is possible but gives no log and no list, so the stub is the better choice.

Safety notes:

* Filter only by CC-ID and only on the popup path. Never drop the removal (0x154dfxx) or the CC roll.
* Only this one ID. Other transmission messages ("Transmission malfunction", "Position P not engaged – vehicle may roll away") must
  keep popping up. The cluster still shows and sounds this message in any case.
* `g_safe` (safe mode) and an unknown build must skip the hook, like the other hooks.

## 4. Testing in IDEmu

Kind/env: `mini-f54-1703` (MINI F54, HMI 1703, `"cluster": "mid"`, so the HMI uses `CDevCarCCMDriverMOST`). Its V850 bridge
can send MOST Status messages to the HMI:

```
POST /api/v850/push   {"fblock": 224, "inst": 0, "fkt": 512, "data": "<hex>"}
```

(`/api/v850/publish` only reaches functions the HMI subscribed to; `push` also works before that.) Payload for a type-A message,
following the table in section 2 (the string encoding byte and the two enum widths are guesses to check against the readers
0x207fd9c, 0x21f1818 and 0x21ea2b0 first):

```
00            must be 0
01            new
<id hi> <id lo>
00 00         second ID
00            colour
<MOST string: encoding byte, text, 00>   heading "Transmission"
<MOST string>                            long text
00            type A
00            flag
```

Test order: (1) without the plugin hook, a type-A message must open the popup in the IDEmu screen; (2) with step A, the log line
appears and the popup still opens; (3) with step B and the ID in `cc_filter`, no popup, while the message is still in Vehicle
status → Check Control; (4) a different ID still pops up; (5) a removal (`01` → `00` in field 2) for the filtered ID logs "not the
active one - ignore" and nothing else happens.

IDEmu does not model Check Control yet (`idemu/kombi.py` is the G-series guidance service, `idemu/cluster.py` and `canbus.py`
have no CC messages). A small `cc_message(id, type, heading, text)` helper in `idemu/most.py` beside `hud_nav` would make step (1)
repeatable.

## Open items

* The CC-ID itself: step A in the car, or the KOMBI-MINI_M tables with `/Volumes/External` mounted.
* The exact byte layout of fields 5, 6–7 (string encoding) and 8 of NewCCMessage: read the three reader functions or capture one
  real message (step A could also dump the proxy's raw Status bytes).
* Other HMI builds (006_017_006, 1607, 1811, 1903…): the anchor 0x154e2f0–0x154e30c needs a pattern in `tools/hmipatterns.py`.

## 5. Car result 2026-12-11 and the second set of hooks

With 2f32a45 installed ("check control filter hook: 2 words written") the popup appeared shortly after a head unit restart, and
no "CC id" line was logged: the message did not pass 0x154e304. Every place in HmiMain3D that opens the popup was then checked:

* The listener slot +4 of the CCM drivers (popup request) is called only by `CDevCarCCMDriverMOST::onPxyNewCCMessage` (0x154e3b0)
  in the MOST driver; `onPxyCCRoll` (0x154e4ac) only calls slots 0 (list) and +20. Inside onPxyNewCCMessage there is one more
  early exit before 0x154e2f0: 0x154ca54 returns 1 when the message answers a pending details request (slot +12), no popup.
* `CDevCarCCMDriverCAN` (KOMBI_LOW coding) calls slot +4 in `handlePopupRemoval` (0x15482cc), `CDevCarCCMDriverETH` in
  `onNewCCMessageChanged` (0x154ae54). The car's cluster may be coded as CAN Kombi for Check Control.
* All three drivers have one listener: `CDevCarCCMAdapter`. Its slot +4 (thunk 0x1539e10 -> 0x1539e18) takes the CCM record
  (CC-ID in the first halfword, kept at adapter+0x60 for the removal) and passes the popup on to the popup activity.
* `CDevCarCheckControl::handlePopupRequest` (0x152dd48) is the CommonAPI implementation of the same plugin interface
  (IDevCarCheckControl): message type at +0x10, CC-ID at +0x18.
* A message that came before the plugin's hooks were written (at HMI start) passes none of them; the next stop is then the test.

Hooks now (all 1703-490 Build 139, words compared before writing):

| Log line | Hook | Covers |
|---|---|---|
| `CC id 0x.. type ..` | stub at 0x154e304 | new MOST message, before the HMI's type A/B/C decision |
| `CC popup id 0x.. (adapter)` | entry 0x1539e18 | every popup request of the CAN, MOST and ETH drivers |
| `CC popup id 0x.. type .. (CheckControl)` | entry 0x152dd48 | the CommonAPI path |

With an ID in `cc_filter` the MOST stub makes it type C, and the two entry hooks return without calling the original (the adapter
then never stores it as the active popup, so a later removal for it does nothing).
